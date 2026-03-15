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
// IConversationObserver — implement to receive backend events
// ---------------------------------------------------------------------------

/// Pure interface for receiving events from ConversationEngine.
/// All methods are called from the background thread that drives the engine.
/// Implementations must be thread-safe if they touch shared state.
class IConversationObserver {
public:
    virtual ~IConversationObserver() = default;

    /// The orchestrator is deciding which agent to route to.
    virtual void on_orchestrator_deciding() = 0;

    /// The orchestrator chose @p agent_name to respond next.
    virtual void on_orchestrator_decision(const std::string& agent_name) = 0;

    /// Agent @p agent_name has started generating a response.
    virtual void on_agent_started(const std::string& agent_name) = 0;

    /// A streaming token arrived from @p agent_name.
    virtual void on_token(const std::string& agent_name, const std::string& token) = 0;

    /// Agent @p agent_name finished; @p full_response is the complete text.
    virtual void on_agent_finished(const std::string& agent_name,
                                   const std::string& full_response) = 0;

    /// Called before executing a tool that has confirm_before_execute = true.
    /// Return true to allow execution, false to skip it.
    /// Default implementation allows all tools (safe for headless/automated use).
    virtual bool on_tool_confirm(const std::string& tool_name,
                                 const std::string& arguments) {
        (void)tool_name; (void)arguments;
        return true;
    }

    /// A tool is about to be executed.
    virtual void on_tool_executing(const std::string& tool_name,
                                   const std::string& arguments) = 0;

    /// A tool finished with @p result.
    virtual void on_tool_result(const std::string& result) = 0;

    /// Usage stats for a completed API call.
    /// @p agent_name is "orchestrator" for routing calls.
    virtual void on_usage(const std::string& agent_name, const UsageStats& usage) = 0;

    /// The engine yielded back to the user (orchestrator returned "user").
    virtual void on_yield_to_user() = 0;

    /// A fatal error occurred; the turn was aborted.
    virtual void on_error(const std::string& message) = 0;
};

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
