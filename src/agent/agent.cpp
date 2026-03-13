/// @file agent.cpp
/// @brief Stub implementation of the Agent class.

#include "agent/agent.hpp"

namespace peep {

Agent::Agent(AgentConfig config)
    : config_(std::move(config)) {}

void Agent::generate_response(
    Conversation& conversation,
    AsyncHttpClient& client,
    const std::vector<ToolConfig>& tools,
    std::function<void(StreamEvent)> callback) {
    // Build the message list for this agent
    auto messages = conversation.get_history_for_agent(config_);

    // Delegate to the HTTP client for streaming
    client.chat_completion(config_.model, messages, tools, std::move(callback));
}

const AgentConfig& Agent::config() const {
    return config_;
}

} // namespace peep
