/// @file http_client.cpp
/// @brief Stub implementation of AsyncHttpClient.
///
/// Full implementation will use standalone Asio with SSL streams to connect
/// to the OpenRouter API and parse Server-Sent Events for streaming responses.
/// For now this file is a compilation stub.

#include "http/http_client.hpp"

#include <future>
#include <stdexcept>
#include <string>
#include <thread>

namespace peep {

// ---------------------------------------------------------------------------
// Pimpl struct — will hold io_context, ssl::context, etc.
// ---------------------------------------------------------------------------
struct AsyncHttpClient::Impl {
    std::string api_key;
    std::string base_url;
    // TODO: asio::io_context io_ctx;
    // TODO: asio::ssl::context ssl_ctx{asio::ssl::context::tls_client};
    // TODO: std::vector<std::thread> threads;
};

// ---------------------------------------------------------------------------
// Construction / destruction
// ---------------------------------------------------------------------------

AsyncHttpClient::AsyncHttpClient(const std::string& api_key, const std::string& base_url)
    : impl_(std::make_unique<Impl>()) {
    impl_->api_key  = api_key;
    impl_->base_url = base_url;
}

AsyncHttpClient::~AsyncHttpClient() {
    stop();
}

// ---------------------------------------------------------------------------
// Lifecycle
// ---------------------------------------------------------------------------

void AsyncHttpClient::start() {
    // TODO: post a work guard and launch thread pool
}

void AsyncHttpClient::stop() {
    // TODO: remove work guard, join threads
}

// ---------------------------------------------------------------------------
// API methods (stubs)
// ---------------------------------------------------------------------------

void AsyncHttpClient::chat_completion(
    const std::string& /*model*/,
    const std::vector<Message>& /*messages*/,
    const std::vector<ToolConfig>& /*tools*/,
    StreamCallback callback) {
    // Stub: immediately signal done
    if (callback) {
        callback(StreamError{"AsyncHttpClient::chat_completion not yet implemented"});
    }
}

std::future<std::string> AsyncHttpClient::chat_completion_sync(
    const std::string& /*model*/,
    const std::vector<Message>& /*messages*/,
    const std::vector<ToolConfig>& /*tools*/) {
    std::promise<std::string> p;
    p.set_exception(std::make_exception_ptr(
        std::runtime_error("AsyncHttpClient::chat_completion_sync not yet implemented")));
    return p.get_future();
}

} // namespace peep
