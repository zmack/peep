#pragma once

/// @file orchestrator.hpp
/// @brief Declares the Orchestrator class that routes conversation turns
///        to the appropriate agent (or back to the user).
///
/// The Orchestrator calls the configured LLM with a meta-prompt describing
/// all available agents and the recent conversation, and parses its JSON
/// response to determine who should speak next.

#include "agent/conversation.hpp"
#include "core/types.hpp"
#include "http/http_client.hpp"

#include <future>
#include <string>
#include <vector>

namespace peep {

/// Routing orchestrator for multi-agent conversations.
class Orchestrator {
public:
    /// Construct the orchestrator from its configuration.
    explicit Orchestrator(OrchestratorConfig config);

    /// Asynchronously decide which agent (or "user") should speak next.
    ///
    /// @param conversation     The current shared conversation history.
    /// @param client           HTTP client used to call the orchestrator LLM.
    /// @param agents           List of available agents to route to.
    /// @param turns_remaining  Minimum additional agent turns still required.
    ///                         When > 0, "user" is excluded from the prompt.
    /// @return  A future resolving to {chosen_agent_name, usage}.
    ///          chosen_agent_name is "user" to yield back to the user.
    std::future<std::pair<std::string, UsageStats>> decide_next_agent(
        Conversation&                   conversation,
        AsyncHttpClient&                client,
        const std::vector<AgentConfig>& agents,
        int                             turns_remaining = 0);

private:
    OrchestratorConfig config_;

    /// Build the system + user messages for the orchestrator prompt.
    std::vector<Message> build_prompt(
        Conversation&                   conversation,
        const std::vector<AgentConfig>& agents,
        int                             turns_remaining) const;
};

} // namespace peep
