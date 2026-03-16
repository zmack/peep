#pragma once

/// @file agent.hpp
/// @brief Declares the Agent class representing a single LLM agent participant.
///
/// Each Agent holds an AgentConfig and can generate a response for the
/// current conversation by delegating to an AsyncHttpClient.

#include "agent/conversation.hpp"
#include "core/types.hpp"
#include "http/http_client.hpp"

#include <functional>
#include <string>
#include <vector>

namespace peep {

/// A single named LLM agent that can participate in a shared conversation.
class Agent {
public:
    /// Construct an agent from its configuration.
    explicit Agent(AgentConfig config);

    /// Generate a response and stream it back via @p callback.
    ///
    /// This call is asynchronous; it returns immediately.  The @p callback
    /// will be invoked (possibly on a background thread) for each StreamEvent,
    /// ending with StreamDone or StreamError.
    void generate_response(
        Conversation&                    conversation,
        AsyncHttpClient&                 client,
        const std::vector<ToolConfig>&   tools,
        const std::vector<AgentConfig>&  all_agents,
        std::function<void(StreamEvent)> callback);

    /// Read-only access to the agent's configuration.
    [[nodiscard]] const AgentConfig& config() const;

private:
    AgentConfig config_;
};

} // namespace peep
