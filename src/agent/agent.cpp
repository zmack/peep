/// @file agent.cpp
/// @brief Stub implementation of the Agent class.

#include "agent/agent.hpp"

namespace peep {

Agent::Agent(AgentConfig config)
    : config_(std::move(config)) {}

void Agent::generate_response(
    Conversation&                    conversation,
    AsyncHttpClient&                 client,
    const std::vector<ToolConfig>&   tools,
    const std::vector<AgentConfig>&  all_agents,
    std::function<void(StreamEvent)> callback) {
    auto messages = conversation.get_history_for_agent(config_, all_agents);
    client.chat_completion(config_.model, messages, tools, std::move(callback));
}

const AgentConfig& Agent::config() const {
    return config_;
}

} // namespace peep
