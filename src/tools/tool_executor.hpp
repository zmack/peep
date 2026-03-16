#pragma once

/// @file tool_executor.hpp
/// @brief Standalone tool-call execution logic, decoupled from HTTP/UI.
///
/// execute_tool_calls() handles one round of tool calls produced by an agent:
///   1. For each ToolCall, checks confirm_before_execute via the observer.
///   2. Executes (or skips) the tool via the registry.
///   3. Appends a role:"tool" message to the session for each result.
///   4. Notifies the observer of progress and results.
///
/// Extracted from ConversationEngine so it can be unit-tested without the
/// HTTP client dependency.

#include "backend/observer.hpp"
#include "core/types.hpp"
#include "session/session.hpp"
#include "tools/tool_registry.hpp"

#include <string>
#include <vector>

namespace peep {

/// Execute a batch of tool calls produced by @p agent_name.
///
/// Results are appended to @p session as role:"tool" messages.
/// The observer is notified before and after each execution.
void execute_tool_calls(const std::string&           agent_name,
                        const std::vector<ToolCall>& calls,
                        ToolRegistry&                tools,
                        Session&                     session,
                        IConversationObserver&        observer);

} // namespace peep
