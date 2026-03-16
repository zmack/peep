#pragma once

/// @file web_observer.hpp
/// @brief IConversationObserver implementation that pushes SSE events.

#include "backend/observer.hpp"
#include "core/types.hpp"

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <future>
#include <mutex>
#include <optional>
#include <string>

namespace peep::web {

/// A single SSE event buffered for delivery.
struct SseEvent {
    uint64_t    seq{0};
    std::string event;   ///< SSE `event:` field
    std::string data;    ///< SSE `data:` field (JSON string)
};

/// Observer that serialises every engine event to SSE and pushes it into
/// a ring buffer shared with the streaming endpoint.
///
/// All observer callbacks may be called from background/Asio threads.
/// Internal state is protected by mutex_.
class WebObserver : public IConversationObserver {
public:
    static constexpr std::size_t kMaxBuffer = 200;

    WebObserver() = default;

    // -----------------------------------------------------------------------
    // IConversationObserver
    // -----------------------------------------------------------------------
    void on_orchestrator_deciding() override;
    void on_orchestrator_decision(const std::string& agent_name) override;
    void on_agent_started(const std::string& agent_name) override;
    void on_token(const std::string& agent_name, const std::string& token) override;
    void on_agent_finished(const std::string& agent_name,
                           const std::string& full_response) override;
    bool on_tool_confirm(const std::string& tool_name,
                         const std::string& arguments) override;
    void on_tool_executing(const std::string& tool_name,
                           const std::string& arguments) override;
    void on_tool_result(const std::string& result) override;
    void on_usage(const std::string& agent_name, const UsageStats& usage) override;
    void on_yield_to_user() override;
    void on_error(const std::string& message) override;

    // -----------------------------------------------------------------------
    // SSE delivery interface (called from SSE endpoint thread)
    // -----------------------------------------------------------------------

    /// Block until a new event with seq > last_seq is available, then return
    /// all buffered events with seq > last_seq.  Returns empty if the observer
    /// is closed.
    std::deque<SseEvent> wait_for_events(uint64_t last_seq);

    /// Signal that the session/turn is over so the SSE endpoint can exit.
    void close();

    /// Register a callback that resolves a pending tool_confirm promise.
    /// Called from the /tool-confirm REST handler.
    void resolve_tool_confirm(const std::string& tool_name, bool allow);

private:
    void push_event(const std::string& event, const std::string& json_data);

    std::mutex              mutex_;
    std::condition_variable cv_;
    std::deque<SseEvent>    buffer_;
    uint64_t                next_seq_{1};
    bool                    closed_{false};

    // tool confirmation: one pending promise per tool invocation
    std::optional<std::promise<bool>> pending_confirm_;
};

} // namespace peep::web
