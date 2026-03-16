#pragma once

/// @file observer.hpp
/// @brief IConversationObserver — pure interface for backend events.
///
/// Separated from conversation_engine.hpp so that components like
/// tool_executor can depend on the observer interface without pulling
/// in the HTTP client headers.

#include "core/types.hpp"

#include <string>

namespace peep {

/// Pure interface for receiving events from ConversationEngine.
/// All methods are called from the background thread that drives the engine.
/// Implementations must be thread-safe if they touch shared state.
class IConversationObserver {
public:
    virtual ~IConversationObserver() = default;

    virtual void on_orchestrator_deciding() = 0;
    virtual void on_orchestrator_decision(const std::string& agent_name) = 0;
    virtual void on_agent_started(const std::string& agent_name) = 0;
    virtual void on_token(const std::string& agent_name, const std::string& token) = 0;
    virtual void on_agent_finished(const std::string& agent_name,
                                   const std::string& full_response) = 0;

    /// Called before executing a tool with confirm_before_execute = true.
    /// Return true to allow, false to skip.  Default: allow all.
    virtual bool on_tool_confirm(const std::string& tool_name,
                                 const std::string& arguments) {
        (void)tool_name; (void)arguments;
        return true;
    }

    virtual void on_tool_executing(const std::string& tool_name,
                                   const std::string& arguments) = 0;
    virtual void on_tool_result(const std::string& result) = 0;
    virtual void on_usage(const std::string& agent_name, const UsageStats& usage) = 0;
    virtual void on_yield_to_user() = 0;
    virtual void on_error(const std::string& message) = 0;
};

} // namespace peep
