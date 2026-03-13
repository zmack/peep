/// @file orchestrator.cpp
/// @brief Stub implementation of the Orchestrator class.

#include "agent/orchestrator.hpp"

#include <future>
#include <sstream>
#include <stdexcept>
#include <string>

namespace peep {

Orchestrator::Orchestrator(OrchestratorConfig config)
    : config_(std::move(config)) {}

std::vector<Message> Orchestrator::build_prompt(
    Conversation& conversation,
    const std::vector<AgentConfig>& agents) const {
    std::vector<Message> msgs;

    // System message with orchestrator's meta-instructions
    {
        Message sys;
        sys.role    = "system";
        sys.content = config_.system_prompt;
        msgs.push_back(std::move(sys));
    }

    // Describe available agents
    {
        std::ostringstream oss;
        oss << "Available agents:" << std::endl;
        for (const auto& a : agents) {
            oss << "  - " << a.name << ": " << a.description << std::endl;
        }
        Message agent_info;
        agent_info.role    = "user";
        agent_info.content = oss.str();
        msgs.push_back(std::move(agent_info));
    }

    // Append recent conversation history (up to max_history_messages)
    auto history = conversation.get_history();
    int  max     = config_.max_history_messages;
    auto start   = (static_cast<int>(history.size()) > max)
                       ? history.begin() + (static_cast<int>(history.size()) - max)
                       : history.begin();
    for (auto it = start; it != history.end(); ++it) {
        msgs.push_back(*it);
    }

    return msgs;
}

std::future<std::string> Orchestrator::decide_next_agent(
    Conversation& conversation,
    AsyncHttpClient& client,
    const std::vector<AgentConfig>& agents) {
    auto prompt = build_prompt(conversation, agents);
    // Delegate to the HTTP client (sync flavour for simplicity in the stub)
    return client.chat_completion_sync(config_.model, prompt, {});
}

} // namespace peep
