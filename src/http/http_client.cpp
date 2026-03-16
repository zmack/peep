/// @file http_client.cpp
/// @brief Full async HTTPS client implementation using standalone Asio + OpenSSL.
///
/// Implements AsyncHttpClient with per-request SSL connections to the
/// OpenRouter (OpenAI-compatible) API, supporting both streaming (SSE) and
/// non-streaming chat completion modes.

#include "http/http_client.hpp"
#include "http/sse_parser.hpp"
#include "logging/logger.hpp"

// Asio / SSL
#include <asio.hpp>
#include <asio/ssl.hpp>
#include <asio/executor_work_guard.hpp>

// OpenSSL for system CA paths
#include <openssl/ssl.h>

// nlohmann/json
#include <nlohmann/json.hpp>

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <future>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace peep {

namespace {

// -------------------------------------------------------------------------
// JSON serialization helpers
// -------------------------------------------------------------------------

/// Serialize a vector of Messages into a JSON array (OpenAI format).
nlohmann::json messages_to_json(const std::vector<Message>& messages) {
    nlohmann::json arr = nlohmann::json::array();
    for (const auto& msg : messages) {
        nlohmann::json obj;
        obj["role"]    = msg.role;
        obj["content"] = msg.content;

        if (msg.tool_call_id.has_value()) {
            obj["tool_call_id"] = *msg.tool_call_id;
        }

        if (msg.tool_calls.has_value() && !msg.tool_calls->empty()) {
            nlohmann::json tc_arr = nlohmann::json::array();
            for (const auto& tc : *msg.tool_calls) {
                nlohmann::json tc_obj;
                tc_obj["id"]   = tc.id;
                tc_obj["type"] = "function";
                tc_obj["function"]["name"]      = tc.function_name;
                tc_obj["function"]["arguments"] = tc.arguments;
                tc_arr.push_back(std::move(tc_obj));
            }
            obj["tool_calls"] = std::move(tc_arr);
        }

        arr.push_back(std::move(obj));
    }
    return arr;
}

/// Serialize a vector of ToolConfig into OpenAI-compatible JSON tools array.
nlohmann::json tools_to_json(const std::vector<ToolConfig>& tools) {
    nlohmann::json arr = nlohmann::json::array();
    for (const auto& tool : tools) {
        nlohmann::json obj;
        obj["type"] = "function";
        obj["function"]["name"]        = tool.name;
        obj["function"]["description"] = tool.description;

        // parameters_schema is already a JSON string — parse and embed it
        if (!tool.parameters_schema.empty()) {
            try {
                obj["function"]["parameters"] = nlohmann::json::parse(tool.parameters_schema);
            } catch (...) {
                obj["function"]["parameters"] = nlohmann::json::object();
            }
        } else {
            obj["function"]["parameters"] = nlohmann::json::object();
        }

        arr.push_back(std::move(obj));
    }
    return arr;
}

// -------------------------------------------------------------------------
// HTTP request builder
// -------------------------------------------------------------------------

/// Build the JSON request body for /api/v1/chat/completions.
/// Returns the nlohmann::json object so callers can both log (dump(2)) and
/// send (dump()) without rebuilding the structure twice.
nlohmann::json build_body(
    const std::string&             model,
    const std::vector<Message>&    messages,
    const std::vector<ToolConfig>& tools,
    bool                           stream) {

    nlohmann::json body;
    body["model"]    = model;
    body["messages"] = messages_to_json(messages);
    body["stream"]   = stream;

    if (!tools.empty()) {
        body["tools"] = tools_to_json(tools);
    }

    return body;
}

/// Build the raw HTTP/1.1 POST request string given a pre-serialised body.
std::string build_request(
    const std::string& host,
    const std::string& path,
    const std::string& api_key,
    const std::string& body_str) {

    std::ostringstream req;
    req << "POST " << path << " HTTP/1.1\r\n"
        << "Host: "           << host    << "\r\n"
        << "User-Agent: peep/1.0\r\n"
        << "Content-Type: application/json\r\n"
        << "Authorization: Bearer " << api_key << "\r\n"
        << "Accept: text/event-stream\r\n"
        << "Connection: close\r\n"
        << "Content-Length: " << body_str.size() << "\r\n"
        << "\r\n"
        << body_str;

    return req.str();
}

// -------------------------------------------------------------------------
// Chunked encoding decoder
// -------------------------------------------------------------------------

/// Parse next chunk from a chunked-transfer-encoded buffer.
/// Returns the chunk data appended to @p output and advances @p pos past it.
/// Returns false when no complete chunk is available yet, or true when the
/// terminal zero-length chunk has been consumed (stream complete).
enum class ChunkResult { kNeedMore, kGotChunk, kTerminal, kError };

ChunkResult decode_next_chunk(const std::string& buf, std::size_t& pos, std::string& chunk_out) {
    // Find CRLF after chunk-size line
    auto crlf = buf.find("\r\n", pos);
    if (crlf == std::string::npos) {
        return ChunkResult::kNeedMore;
    }

    std::string size_str = buf.substr(pos, crlf - pos);
    // Strip optional chunk extensions (after semicolon)
    auto semi = size_str.find(';');
    if (semi != std::string::npos) {
        size_str.resize(semi);
    }
    // Trim whitespace
    while (!size_str.empty() && std::isspace(static_cast<unsigned char>(size_str.front()))) {
        size_str.erase(size_str.begin());
    }
    while (!size_str.empty() && std::isspace(static_cast<unsigned char>(size_str.back()))) {
        size_str.pop_back();
    }

    if (size_str.empty()) {
        return ChunkResult::kError;
    }

    // Parse hex chunk size
    unsigned long chunk_size = 0;
    try {
        chunk_size = std::stoul(size_str, nullptr, 16);
    } catch (...) {
        return ChunkResult::kError;
    }

    if (chunk_size == 0) {
        // Terminal chunk
        pos = crlf + 2;
        return ChunkResult::kTerminal;
    }

    // Make sure we have enough data: size_line CRLF + data + CRLF
    std::size_t data_start = crlf + 2;
    std::size_t data_end   = data_start + chunk_size;
    if (buf.size() < data_end + 2) { // +2 for trailing CRLF
        return ChunkResult::kNeedMore;
    }

    chunk_out = buf.substr(data_start, chunk_size);
    pos = data_end + 2; // skip trailing CRLF
    return ChunkResult::kGotChunk;
}

// -------------------------------------------------------------------------
// SSE / delta JSON parsing
// -------------------------------------------------------------------------

/// Parse one SSE data line and produce a StreamEvent.
/// Returns std::nullopt if the event should be silently ignored.
std::optional<StreamEvent> parse_sse_event(const SSEEvent& event) {
    const std::string& data = event.data;

    if (data == "[DONE]") {
        return StreamDone{};
    }

    try {
        auto j = nlohmann::json::parse(data);

        // Check for API-level error payload
        if (j.contains("error")) {
            std::string msg = j["error"].value("message", data);
            return StreamError{msg};
        }

        if (!j.contains("choices") || j["choices"].empty()) {
            return std::nullopt;
        }

        const auto& choice = j["choices"][0];
        if (!choice.contains("delta")) {
            return std::nullopt;
        }

        const auto& delta = choice["delta"];

        // Tool calls delta
        if (delta.contains("tool_calls") && delta["tool_calls"].is_array() && !delta["tool_calls"].empty()) {
            const auto& tc = delta["tool_calls"][0];
            ToolCallDelta ev;
            ev.id   = tc.value("id", "");

            if (tc.contains("function")) {
                const auto& fn = tc["function"];
                ev.name             = fn.value("name", "");
                ev.arguments_chunk  = fn.value("arguments", "");
            }
            return ev;
        }

        // Text content delta
        if (delta.contains("content") && delta["content"].is_string()) {
            std::string content = delta["content"].get<std::string>();
            if (!content.empty()) {
                return TokenDelta{std::move(content)};
            }
        }

        // Finish reason present (stream end) — extract usage if available
        if (choice.contains("finish_reason") && !choice["finish_reason"].is_null()) {
            if (j.contains("usage") && j["usage"].is_object()) {
                const auto& u = j["usage"];
                StreamUsage su;
                su.stats.prompt_tokens     = u.value("prompt_tokens", 0);
                su.stats.completion_tokens = u.value("completion_tokens", 0);
                su.stats.cost              = u.value("cost", 0.0);
                return su;
            }
            return std::nullopt; // the "[DONE]" line will follow
        }

    } catch (const nlohmann::json::exception& ex) {
        return StreamError{std::string("JSON parse error: ") + ex.what()};
    }

    return std::nullopt;
}

// -------------------------------------------------------------------------
// Per-request connection class
// -------------------------------------------------------------------------

/// Manages a single async HTTPS request.  Kept alive via shared_ptr until
/// the response has been fully consumed or an error occurs.
class HttpsConnection : public std::enable_shared_from_this<HttpsConnection> {
public:
    using Callback = AsyncHttpClient::StreamCallback;

    HttpsConnection(
        asio::io_context&    io_ctx,
        asio::ssl::context&  ssl_ctx,
        std::string          host,
        std::string          request_str,
        bool                 streaming,
        Callback             callback,
        std::shared_ptr<std::promise<std::pair<std::string, UsageStats>>> sync_promise = nullptr,
        std::shared_ptr<RequestLogger>             logger       = nullptr,
        int                                        log_index    = 0)
        : resolver_(io_ctx)
        , ssl_stream_(io_ctx, ssl_ctx)
        , host_(std::move(host))
        , request_str_(std::move(request_str))
        , streaming_(streaming)
        , callback_(std::move(callback))
        , sync_promise_(std::move(sync_promise))
        , logger_(std::move(logger))
        , log_index_(log_index) {}

    void start() {
        auto self = shared_from_this();
        resolver_.async_resolve(
            host_, "443",
            [self](const asio::error_code& ec, asio::ip::tcp::resolver::results_type results) {
                if (ec) {
                    self->on_error("resolve: " + ec.message());
                    return;
                }
                self->on_resolved(std::move(results));
            });
    }

private:
    asio::ip::tcp::resolver                    resolver_;
    asio::ssl::stream<asio::ip::tcp::socket>   ssl_stream_;
    asio::streambuf                            read_buf_;
    std::string                                host_;
    std::string                                request_str_;
    bool                                       streaming_;
    Callback                                   callback_;
    std::shared_ptr<std::promise<std::pair<std::string, UsageStats>>> sync_promise_;
    std::shared_ptr<RequestLogger>             logger_;
    int                                        log_index_{0};
    SSEParser                                  sse_parser_;
    // HTTP response state
    int         http_status_{0};
    bool        headers_done_{false};
    bool        chunked_{false};
    int         content_length_{-1};
    std::string response_body_; // for non-streaming or error body
    bool        finished_{false}; // guard against on_eof/on_error firing twice

    // For chunked decoding
    std::string chunk_decode_buf_;

    // Accumulates decoded SSE text for logging (streaming mode only)
    std::string log_buf_;

    // -----------------------------------------------------------------------

    void on_resolved(asio::ip::tcp::resolver::results_type results) {
        auto self = shared_from_this();
        asio::async_connect(
            ssl_stream_.lowest_layer(), results,
            [self](const asio::error_code& ec, const asio::ip::tcp::endpoint&) {
                if (ec) {
                    self->on_error("connect: " + ec.message());
                    return;
                }
                self->on_connected();
            });
    }

    void on_connected() {
        // SNI
        SSL_set_tlsext_host_name(ssl_stream_.native_handle(), host_.c_str());

        auto self = shared_from_this();
        ssl_stream_.async_handshake(
            asio::ssl::stream_base::client,
            [self](const asio::error_code& ec) {
                if (ec) {
                    self->on_error("handshake: " + ec.message());
                    return;
                }
                self->on_handshake_done();
            });
    }

    void on_handshake_done() {
        auto self = shared_from_this();
        asio::async_write(
            ssl_stream_,
            asio::buffer(request_str_),
            [self](const asio::error_code& ec, std::size_t /*bytes*/) {
                if (ec) {
                    self->on_error("write: " + ec.message());
                    return;
                }
                self->read_status_line();
            });
    }

    // -----------------------------------------------------------------------
    // Status line + headers
    // -----------------------------------------------------------------------

    void read_status_line() {
        auto self = shared_from_this();
        asio::async_read_until(
            ssl_stream_, read_buf_, "\r\n",
            [self](const asio::error_code& ec, std::size_t /*bytes*/) {
                if (ec) {
                    self->on_error("read status: " + ec.message());
                    return;
                }
                self->parse_status_line();
            });
    }

    void parse_status_line() {
        std::istream is(&read_buf_);
        std::string line;
        std::getline(is, line);
        // Remove trailing \r
        if (!line.empty() && line.back() == '\r') line.pop_back();

        // "HTTP/1.1 200 OK"
        std::istringstream ss(line);
        std::string version;
        ss >> version >> http_status_;

        read_headers();
    }

    void read_headers() {
        auto self = shared_from_this();
        asio::async_read_until(
            ssl_stream_, read_buf_, "\r\n\r\n",
            [self](const asio::error_code& ec, std::size_t /*bytes*/) {
                if (ec) {
                    self->on_error("read headers: " + ec.message());
                    return;
                }
                self->parse_headers();
            });
    }

    void parse_headers() {
        std::istream is(&read_buf_);
        std::string line;
        while (std::getline(is, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty()) break; // end of headers

            // Lower-case header name for comparison
            auto colon = line.find(':');
            if (colon == std::string::npos) continue;

            std::string name  = line.substr(0, colon);
            std::string value = line.substr(colon + 1);
            // ltrim value
            while (!value.empty() && value.front() == ' ') value.erase(value.begin());

            std::transform(name.begin(), name.end(), name.begin(), ::tolower);
            std::transform(value.begin(), value.end(), value.begin(), ::tolower);

            if (name == "transfer-encoding" && value.find("chunked") != std::string::npos) {
                chunked_ = true;
            }
            if (name == "content-length") {
                try { content_length_ = std::stoi(value); } catch (...) {}
            }
        }
        headers_done_ = true;

        // Non-2xx responses (redirects, client/server errors): collect body and fail.
        if (http_status_ < 200 || http_status_ >= 300) {
            read_error_body();
            return;
        }

        // Begin reading body
        // Drain any data already buffered (read_buf_ may have body bytes)
        if (read_buf_.size() > 0) {
            std::string already(
                asio::buffers_begin(read_buf_.data()),
                asio::buffers_end(read_buf_.data()));
            read_buf_.consume(read_buf_.size());
            process_body_chunk(already);
        }

        if (!is_complete()) {
            read_more_body();
        }
    }

    // -----------------------------------------------------------------------
    // Error body collection (for 4xx/5xx)
    // -----------------------------------------------------------------------

    void read_error_body() {
        // Drain already-buffered data
        if (read_buf_.size() > 0) {
            std::string already(
                asio::buffers_begin(read_buf_.data()),
                asio::buffers_end(read_buf_.data()));
            read_buf_.consume(read_buf_.size());
            response_body_ += already;
        }

        auto self = shared_from_this();
        asio::async_read(
            ssl_stream_, read_buf_,
            asio::transfer_at_least(1),
            [self](const asio::error_code& ec, std::size_t bytes) {
                if (bytes > 0) {
                    std::string chunk(
                        asio::buffers_begin(self->read_buf_.data()),
                        asio::buffers_end(self->read_buf_.data()));
                    self->read_buf_.consume(self->read_buf_.size());
                    self->response_body_ += chunk;
                }
                // EOF or other error means we're done collecting body
                if (!ec || ec == asio::error::eof ||
                    ec.category() == asio::error::get_ssl_category()) {
                    self->on_error("HTTP " + std::to_string(self->http_status_) + ": " + self->response_body_);
                } else if (ec) {
                    self->on_error("HTTP " + std::to_string(self->http_status_) + ": " + self->response_body_);
                } else {
                    self->read_error_body();
                }
            });
    }

    // -----------------------------------------------------------------------
    // Body reading loop
    // -----------------------------------------------------------------------

    void read_more_body() {
        auto self = shared_from_this();
        asio::async_read(
            ssl_stream_, read_buf_,
            asio::transfer_at_least(1),
            [self](const asio::error_code& ec, std::size_t bytes) {
                if (bytes > 0) {
                    std::string chunk(
                        asio::buffers_begin(self->read_buf_.data()),
                        asio::buffers_end(self->read_buf_.data()));
                    self->read_buf_.consume(self->read_buf_.size());
                    self->process_body_chunk(chunk);
                }

                if (ec) {
                    bool is_eof = (ec == asio::error::eof);
                    // SSL short_read is essentially EOF
                    bool is_ssl_eof = (ec.category() == asio::error::get_ssl_category());
                    if (is_eof || is_ssl_eof) {
                        self->on_eof();
                    } else {
                        self->on_error("read body: " + ec.message());
                    }
                    return;
                }

                if (!self->is_complete()) {
                    self->read_more_body();
                }
            });
    }

    /// Feed a raw body chunk through chunked decoder (if applicable) and into
    /// the SSE parser or plain body accumulator.
    void process_body_chunk(const std::string& raw) {
        if (chunked_) {
            chunk_decode_buf_ += raw;
            std::size_t pos = 0;
            while (true) {
                std::string chunk_data;
                ChunkResult r = decode_next_chunk(chunk_decode_buf_, pos, chunk_data);
                if (r == ChunkResult::kNeedMore) {
                    break;
                } else if (r == ChunkResult::kError) {
                    on_error("chunked encoding decode error");
                    return;
                } else if (r == ChunkResult::kTerminal) {
                    chunk_decode_buf_ = chunk_decode_buf_.substr(pos);
                    on_eof();
                    return;
                } else { // kGotChunk
                    if (streaming_) {
                        feed_sse(chunk_data);
                    } else {
                        response_body_ += chunk_data;
                    }
                }
            }
            // Keep unprocessed tail
            chunk_decode_buf_ = chunk_decode_buf_.substr(pos);
        } else {
            if (streaming_) {
                feed_sse(raw);
            } else {
                response_body_ += raw;
            }
        }
    }

    void feed_sse(const std::string& data) {
        log_buf_ += data;
        sse_parser_.feed(data);
        for (auto& ev : sse_parser_.get_events()) {
            if (ev.data == "[DONE]") {
                if (callback_) callback_(StreamDone{});
                return;
            }
            auto stream_event = parse_sse_event(ev);
            if (stream_event.has_value()) {
                if (callback_) callback_(std::move(*stream_event));
                // If we emitted a done/error, stop processing
                if (std::holds_alternative<StreamDone>(*stream_event) ||
                    std::holds_alternative<StreamError>(*stream_event)) {
                    return;
                }
            }
        }

        if (sse_parser_.is_done()) {
            if (callback_) callback_(StreamDone{});
        }
    }

    // -----------------------------------------------------------------------
    // Completion helpers
    // -----------------------------------------------------------------------

    bool is_complete() const {
        if (chunked_) return false; // terminal chunk triggers done via on_eof
        if (content_length_ >= 0) {
            return static_cast<int>(response_body_.size()) >= content_length_;
        }
        return false;
    }

    void on_eof() {
        if (finished_) return;
        finished_ = true;
        if (streaming_) {
            if (logger_ && logger_->is_open()) {
                logger_->write_response(log_index_, log_buf_);
            }
            if (callback_) callback_(StreamDone{});
        } else {
            // Non-streaming: parse the full response body
            finish_sync();
        }
    }

    void finish_sync() {
        if (logger_ && logger_->is_open()) {
            logger_->write_response(log_index_, response_body_);
        }
        try {
            auto j = nlohmann::json::parse(response_body_);
            if (j.contains("error")) {
                std::string msg = j["error"].value("message", response_body_);
                fail_sync(msg);
                return;
            }
            const auto& content_val = j["choices"][0]["message"]["content"];
            std::string content = content_val.is_string() ? content_val.get<std::string>() : "";

            UsageStats usage;
            if (j.contains("usage") && j["usage"].is_object()) {
                const auto& u = j["usage"];
                usage.prompt_tokens     = u.value("prompt_tokens", 0);
                usage.completion_tokens = u.value("completion_tokens", 0);
                usage.cost              = u.value("cost", 0.0);
            }

            if (sync_promise_) {
                sync_promise_->set_value({std::move(content), usage});
            } else if (callback_) {
                callback_(TokenDelta{content});
                callback_(StreamUsage{usage});
                callback_(StreamDone{});
            }
        } catch (const std::exception& ex) {
            fail_sync(std::string("JSON parse error: ") + ex.what());
        }
    }

    void on_error(const std::string& msg) {
        if (finished_) return;
        finished_ = true;
        // Log whatever body was accumulated before the error.
        if (logger_ && logger_->is_open()) {
            const std::string& body = !response_body_.empty() ? response_body_ : log_buf_;
            logger_->write_response(log_index_, "[ERROR] " + msg + "\n" + body);
        }
        if (streaming_) {
            if (callback_) callback_(StreamError{msg});
        } else {
            fail_sync(msg);
        }
    }

    void fail_sync(const std::string& msg) {
        if (sync_promise_) {
            try {
                sync_promise_->set_exception(
                    std::make_exception_ptr(std::runtime_error(msg)));
            } catch (...) {}
        } else if (callback_) {
            callback_(StreamError{msg});
        }
    }
};

} // anonymous namespace

// ---------------------------------------------------------------------------
// Pimpl
// ---------------------------------------------------------------------------

struct AsyncHttpClient::Impl {
    std::string          api_key;
    std::string          base_url;
    std::string          host;   ///< e.g. "openrouter.ai"
    std::string          path_prefix; ///< e.g. "/api/v1"

    asio::io_context     io_ctx;
    asio::ssl::context   ssl_ctx{asio::ssl::context::tlsv12_client};

    using WorkGuard = asio::executor_work_guard<asio::io_context::executor_type>;
    std::unique_ptr<WorkGuard> work_guard;

    std::vector<std::thread> threads;

    std::shared_ptr<RequestLogger> logger;

    Impl() = default;
};

// ---------------------------------------------------------------------------
// Construction / destruction
// ---------------------------------------------------------------------------

AsyncHttpClient::AsyncHttpClient(const std::string& api_key, const std::string& base_url)
    : impl_(std::make_unique<Impl>()) {
    impl_->api_key  = api_key;
    impl_->base_url = base_url;

    // Parse host and path_prefix from base_url.
    // Expected format: https://<host>/path...
    std::string url = base_url;
    if (url.rfind("https://", 0) == 0) url = url.substr(8);
    else if (url.rfind("http://",  0) == 0) url = url.substr(7);

    auto slash = url.find('/');
    if (slash != std::string::npos) {
        impl_->host        = url.substr(0, slash);
        impl_->path_prefix = url.substr(slash);
        // Strip trailing slash
        if (!impl_->path_prefix.empty() && impl_->path_prefix.back() == '/') {
            impl_->path_prefix.pop_back();
        }
    } else {
        impl_->host        = url;
        impl_->path_prefix = "";
    }
}

AsyncHttpClient::~AsyncHttpClient() {
    stop();
}

// ---------------------------------------------------------------------------
// Lifecycle
// ---------------------------------------------------------------------------

void AsyncHttpClient::start() {
    // Configure TLS
    impl_->ssl_ctx.set_verify_mode(asio::ssl::verify_peer);
    // Load system CA certificates
    SSL_CTX_set_default_verify_paths(impl_->ssl_ctx.native_handle());

    // Keep io_context alive even when no handlers are posted
    impl_->work_guard = std::make_unique<Impl::WorkGuard>(
        asio::make_work_guard(impl_->io_ctx.get_executor()));

    // Spin up 2 worker threads
    for (int i = 0; i < 2; ++i) {
        impl_->threads.emplace_back([this] {
            try {
                impl_->io_ctx.run();
            } catch (const std::exception& ex) {
                // Log to stderr; the io_context will stop naturally when all
                // connections are torn down after the uncaught handler throws.
                std::fprintf(stderr, "[peep] Asio worker thread exception: %s\n", ex.what());
            } catch (...) {
                std::fprintf(stderr, "[peep] Asio worker thread: unknown exception\n");
            }
        });
    }
}

void AsyncHttpClient::stop() {
    if (impl_->work_guard) {
        impl_->work_guard->reset();
        impl_->work_guard.reset();
    }
    impl_->io_ctx.stop();
    for (auto& t : impl_->threads) {
        if (t.joinable()) t.join();
    }
    impl_->threads.clear();
}

void AsyncHttpClient::set_logger(std::shared_ptr<RequestLogger> logger) {
    impl_->logger = std::move(logger);
}

// ---------------------------------------------------------------------------
// chat_completion  (streaming)
// ---------------------------------------------------------------------------

void AsyncHttpClient::chat_completion(
    const std::string&             model,
    const std::vector<Message>&    messages,
    const std::vector<ToolConfig>& tools,
    StreamCallback                 callback) {

    const std::string path = impl_->path_prefix + "/chat/completions";
    auto body_json = build_body(model, messages, tools, /*stream=*/true);

    int log_idx = 0;
    if (impl_->logger && impl_->logger->is_open()) {
        log_idx = impl_->logger->next_index();
        impl_->logger->write_request(log_idx, body_json.dump(2));
    }

    std::string req_str = build_request(impl_->host, path, impl_->api_key, body_json.dump());

    auto conn = std::make_shared<HttpsConnection>(
        impl_->io_ctx,
        impl_->ssl_ctx,
        impl_->host,
        std::move(req_str),
        /*streaming=*/true,
        std::move(callback),
        /*sync_promise=*/nullptr,
        impl_->logger,
        log_idx);

    asio::post(impl_->io_ctx, [conn] { conn->start(); });
}

// ---------------------------------------------------------------------------
// chat_completion_sync  (non-streaming)
// ---------------------------------------------------------------------------

std::future<std::pair<std::string, UsageStats>> AsyncHttpClient::chat_completion_sync(
    const std::string&             model,
    const std::vector<Message>&    messages,
    const std::vector<ToolConfig>& tools) {

    auto promise = std::make_shared<std::promise<std::pair<std::string, UsageStats>>>();
    auto future  = promise->get_future();

    const std::string path = impl_->path_prefix + "/chat/completions";
    auto body_json = build_body(model, messages, tools, /*stream=*/false);

    int log_idx = 0;
    if (impl_->logger && impl_->logger->is_open()) {
        log_idx = impl_->logger->next_index();
        impl_->logger->write_request(log_idx, body_json.dump(2));
    }

    std::string req_str = build_request(impl_->host, path, impl_->api_key, body_json.dump());

    auto conn = std::make_shared<HttpsConnection>(
        impl_->io_ctx,
        impl_->ssl_ctx,
        impl_->host,
        std::move(req_str),
        /*streaming=*/false,
        /*callback=*/nullptr,
        /*sync_promise=*/promise,
        impl_->logger,
        log_idx);

    asio::post(impl_->io_ctx, [conn] { conn->start(); });

    return future;
}

} // namespace peep
