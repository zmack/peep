#pragma once

/// @file conversation_engine.hpp
/// @brief Backend orchestration engine, decoupled from any UI framework.
///
/// ConversationEngine owns the agent-turn loop that was previously embedded
/// in App::Impl::run_agent_turn().  It calls an IConversationObserver for
/// every significant event so that callers can display progress however they
/// like (FTXUI, stdout, test doubles, …).

#include "agent/agent.hpp"
#include "agent/conversation.hpp"
#include "agent/orchestrator.hpp"
#include "backend/observer.hpp"
#include "core/types.hpp"
#include "http/http_client.hpp"
#include "session/session.hpp"
#include "tools/tool_registry.hpp"

#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace peep {

// ---------------------------------------------------------------------------
// ConversationEngine
// ---------------------------------------------------------------------------

/// Backend orchestration engine.
///
/// Wire it up with the HTTP client, tool registry, and session, then call
/// run_turn() (synchronous, blocks until the orchestrator yields back to the
/// user or an error occurs).  All progress is reported via the observer.
class ConversationEngine {
public:
    /// Construct the engine from the application configuration.
    ///
    /// @param config    Full application config (agents, tools, orchestrator).
    /// @param session   Active session (engine reads/writes conversation).
    /// @param client    Initialised HTTP client.
    /// @param tools     Loaded tool registry.
    /// @param observer  Event receiver (must outlive this engine).
    ConversationEngine(const AppConfig&      config,
                       Session&              session,
                       AsyncHttpClient&      client,
                       ToolRegistry&         tools,
                       IConversationObserver& observer);

    /// Run one complete agent-turn loop (blocking).
    ///
    /// Loops until the orchestrator returns "user" or an error occurs.
    /// Calls observer methods for every significant event.
    void run_turn();

private:
    const AppConfig&       config_;
    Session&               session_;
    AsyncHttpClient&       client_;
    ToolRegistry&          tools_;
    IConversationObserver& observer_;

    std::unique_ptr<Orchestrator>          orchestrator_;
    std::unordered_map<std::string, Agent> agents_;

    /// Execute all pending tool calls and add their results to the session.
    void handle_tool_calls(const std::string&         agent_name,
                           const std::vector<ToolCall>& calls);

    /// Return the color index for an agent (used by callers that need it).
    [[nodiscard]] uint8_t color_for_agent(const std::string& name) const;
};

} // namespace peep
