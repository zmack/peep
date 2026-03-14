#pragma once

/// @file http_client.hpp
/// @brief Asynchronous HTTPS client for streaming chat completions via the
///        OpenRouter (OpenAI-compatible) API.  Uses standalone Asio + OpenSSL.

#include "core/types.hpp"
#include "logging/logger.hpp"

#include <functional>
#include <future>
#include <memory>
#include <string>
#include <vector>

namespace peep {

/// Asynchronous HTTPS client backed by a standalone Asio io_context.
///
/// Call start() once after construction to spin up the io_context thread pool,
/// then use chat_completion() or chat_completion_sync() to make API calls.
/// Call stop() before destruction.
class AsyncHttpClient {
public:
    /// Callback type invoked once for each StreamEvent produced during streaming.
    using StreamCallback = std::function<void(StreamEvent)>;

    /// Construct the client.
    /// @param api_key   Bearer token sent in the Authorization header.
    /// @param base_url  Root URL of the chat completions API (no trailing slash).
    explicit AsyncHttpClient(
        const std::string& api_key,
        const std::string& base_url = "https://openrouter.ai/api/v1");

    ~AsyncHttpClient();

    // Not copyable.
    AsyncHttpClient(const AsyncHttpClient&)            = delete;
    AsyncHttpClient& operator=(const AsyncHttpClient&) = delete;

    /// Start the internal Asio io_context on a background thread.
    void start();

    /// Stop the io_context and join background threads.
    void stop();

    /// Attach a logger; all subsequent requests will be logged.
    void set_logger(std::shared_ptr<RequestLogger> logger);

    /// Begin a streaming chat completion request.
    ///
    /// The @p callback is invoked from the io_context thread for each event.
    /// It will eventually receive a StreamDone or StreamError event.
    void chat_completion(
        const std::string&          model,
        const std::vector<Message>& messages,
        const std::vector<ToolConfig>& tools,
        StreamCallback              callback);

    /// Synchronous (non-streaming) chat completion.
    ///
    /// @return A future that resolves to the assistant's full message content.
    std::future<std::string> chat_completion_sync(
        const std::string&          model,
        const std::vector<Message>& messages,
        const std::vector<ToolConfig>& tools);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace peep
