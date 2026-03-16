/// @file web_observer.cpp

#include "web/web_observer.hpp"

#include <nlohmann/json.hpp>

#include <chrono>
#include <future>
#include <optional>

namespace peep::web {

using json = nlohmann::json;

// ---------------------------------------------------------------------------
// helpers
// ---------------------------------------------------------------------------

void WebObserver::push_event(const std::string& event, const std::string& data) {
    std::lock_guard lock(mutex_);
    if (closed_) return;
    SseEvent ev;
    ev.seq   = next_seq_++;
    ev.event = event;
    ev.data  = data;
    buffer_.push_back(std::move(ev));
    if (buffer_.size() > kMaxBuffer)
        buffer_.pop_front();
    cv_.notify_all();
}

// ---------------------------------------------------------------------------
// IConversationObserver
// ---------------------------------------------------------------------------

void WebObserver::on_orchestrator_deciding() {
    push_event("orchestrator_deciding", "{}");
}

void WebObserver::on_orchestrator_decision(const std::string& agent_name) {
    push_event("orchestrator_decision",
               json{{"agent_name", agent_name}}.dump());
}

void WebObserver::on_agent_started(const std::string& agent_name) {
    push_event("agent_started", json{{"agent_name", agent_name}}.dump());
}

void WebObserver::on_token(const std::string& agent_name, const std::string& token) {
    push_event("token", json{{"agent_name", agent_name}, {"token", token}}.dump());
}

void WebObserver::on_agent_finished(const std::string& agent_name,
                                    const std::string& full_response) {
    push_event("agent_finished",
               json{{"agent_name", agent_name}, {"full_response", full_response}}.dump());
}

bool WebObserver::on_tool_confirm(const std::string& tool_name,
                                  const std::string& arguments) {
    // Push a tool_confirm SSE event, then block waiting for the browser to POST
    // /tool-confirm, which calls resolve_tool_confirm().
    push_event("tool_confirm",
               json{{"tool_name", tool_name}, {"arguments", arguments}}.dump());

    std::future<bool> fut;
    {
        std::lock_guard lock(mutex_);
        pending_confirm_.emplace();
        fut = pending_confirm_->get_future();
    }

    // 5-minute timeout → auto-deny
    auto status = fut.wait_for(std::chrono::minutes(5));
    return status == std::future_status::ready && fut.get();
}

void WebObserver::on_tool_executing(const std::string& tool_name,
                                    const std::string& arguments) {
    push_event("tool_executing",
               json{{"tool_name", tool_name}, {"arguments", arguments}}.dump());
}

void WebObserver::on_tool_result(const std::string& result) {
    push_event("tool_result", json{{"result", result}}.dump());
}

void WebObserver::on_usage(const std::string& agent_name, const UsageStats& usage) {
    push_event("usage",
               json{{"agent_name", agent_name},
                    {"prompt_tokens", usage.prompt_tokens},
                    {"completion_tokens", usage.completion_tokens},
                    {"cost", usage.cost}}.dump());
}

void WebObserver::on_yield_to_user() {
    push_event("yield_to_user", "{}");
}

void WebObserver::on_error(const std::string& message) {
    push_event("error", json{{"message", message}}.dump());
}

// ---------------------------------------------------------------------------
// SSE delivery
// ---------------------------------------------------------------------------

std::deque<SseEvent> WebObserver::wait_for_events(uint64_t last_seq) {
    std::unique_lock lock(mutex_);
    cv_.wait(lock, [&] {
        return closed_ || (!buffer_.empty() && buffer_.back().seq > last_seq);
    });

    std::deque<SseEvent> result;
    for (const auto& ev : buffer_)
        if (ev.seq > last_seq)
            result.push_back(ev);
    return result;
}

void WebObserver::close() {
    std::lock_guard lock(mutex_);
    closed_ = true;
    cv_.notify_all();
}

void WebObserver::resolve_tool_confirm(const std::string& /*tool_name*/, bool allow) {
    std::lock_guard lock(mutex_);
    if (pending_confirm_) {
        pending_confirm_->set_value(allow);
        pending_confirm_.reset();
    }
}

} // namespace peep::web
