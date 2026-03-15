#pragma once

/// @file conversation.hpp
/// @brief Thread-safe conversation history container.
///
/// Conversation holds an ordered list of Messages and provides thread-safe
/// access so that multiple agents can read from it concurrently while the
/// application may write new messages on a different thread.

#include "core/types.hpp"

#include <cstddef>
#include <shared_mutex>
#include <vector>

#include <nlohmann/json.hpp>

namespace peep {

/// Thread-safe ordered container of conversation messages.
class Conversation {
public:
    Conversation() = default;

    // Movable but not copyable (contains std::shared_mutex).
    Conversation(Conversation&& other) noexcept;
    Conversation& operator=(Conversation&& other) noexcept;
    Conversation(const Conversation&)            = delete;
    Conversation& operator=(const Conversation&) = delete;

    /// Append a message to the history (exclusive write lock).
    void add_message(Message msg);

    /// Return a snapshot of the full message history (shared read lock).
    [[nodiscard]] std::vector<Message> get_history() const;

    /// Return a view of the history formatted for a specific agent.
    ///
    /// Prepends the agent's system prompt as a "system" role message,
    /// adds a multi-agent context preamble listing all participants,
    /// and remaps other agents' messages to role "user" with [name]: prefix.
    ///
    /// @param agent   The agent whose perspective we are building history for.
    /// @param all_agents  All agents in the session (used for context preamble).
    [[nodiscard]] std::vector<Message> get_history_for_agent(
        const AgentConfig&              agent,
        const std::vector<AgentConfig>& all_agents) const;

    /// Number of messages currently stored.
    [[nodiscard]] std::size_t size() const;

    /// Remove all messages.
    void clear();

    /// Serialize to JSON array.
    [[nodiscard]] nlohmann::json to_json() const;

    /// Deserialize from a JSON array produced by to_json().
    static Conversation from_json(const nlohmann::json& j);

private:
    mutable std::shared_mutex mutex_;
    std::vector<Message>      messages_;
};

} // namespace peep
