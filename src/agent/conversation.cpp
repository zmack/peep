/// @file conversation.cpp
/// @brief Implementation of the Conversation class.

#include "agent/conversation.hpp"

#include <chrono>
#include <iomanip>
#include <mutex>
#include <sstream>

namespace peep {

// ---------------------------------------------------------------------------
// Internal helpers
// ---------------------------------------------------------------------------

static std::string iso8601_now() {
    using clock = std::chrono::system_clock;
    auto now    = clock::now();
    auto t      = clock::to_time_t(now);
    std::ostringstream oss;
    oss << std::put_time(std::gmtime(&t), "%Y-%m-%dT%H:%M:%SZ");
    return oss.str();
}

// ---------------------------------------------------------------------------
// Conversation
// ---------------------------------------------------------------------------

Conversation::Conversation(Conversation&& other) noexcept {
    std::unique_lock lock(other.mutex_);
    messages_ = std::move(other.messages_);
}

Conversation& Conversation::operator=(Conversation&& other) noexcept {
    if (this != &other) {
        std::scoped_lock lk(mutex_, other.mutex_);
        messages_ = std::move(other.messages_);
    }
    return *this;
}

void Conversation::add_message(Message msg) {
    if (msg.timestamp.empty()) {
        msg.timestamp = iso8601_now();
    }
    std::unique_lock lock(mutex_);
    messages_.push_back(std::move(msg));
}

std::vector<Message> Conversation::get_history() const {
    std::shared_lock lock(mutex_);
    return messages_;
}

std::vector<Message> Conversation::get_history_for_agent(
    const AgentConfig&              agent,
    const std::vector<AgentConfig>& all_agents) const {

    std::shared_lock lock(mutex_);

    std::vector<Message> result;
    result.reserve(messages_.size() + 1);

    // Build system message: agent's own prompt + multi-agent context preamble
    {
        std::ostringstream sys_content;

        if (!agent.system_prompt.empty()) {
            sys_content << agent.system_prompt << "\n\n";
        }

        // Tell the agent about the multi-agent setup
        sys_content << "You are participating in a multi-agent conversation "
                       "as the agent named \"" << agent.name << "\". "
                       "An orchestrator decides who speaks next.\n"
                       "Other participants in this conversation:\n";
        for (const auto& a : all_agents) {
            if (a.name != agent.name) {
                sys_content << "  - " << a.name << ": " << a.description << "\n";
            }
        }
        sys_content << "Messages from other agents are prefixed with [agent_name]: "
                       "and appear as user-role messages. Treat them as contributions "
                       "from those named agents, not from the human user.\n"
                       "Messages from the human user have no prefix.";

        Message sys;
        sys.role    = "system";
        sys.content = sys_content.str();
        result.push_back(std::move(sys));
    }

    for (const auto& m : messages_) {
        // Assistant messages from OTHER agents must not be sent as "assistant"
        // role — the model would think it produced them itself.  Remap them to
        // "user" with a [name]: prefix so the receiving agent sees them as
        // external contributions from named participants.
        if (m.role == "assistant" && m.agent_name != agent.name) {
            Message remapped;
            remapped.role       = "user";
            remapped.content    = "[" + m.agent_name + "]: " + m.content;
            remapped.agent_name = m.agent_name;
            remapped.timestamp  = m.timestamp;
            result.push_back(std::move(remapped));
        } else {
            result.push_back(m);
        }
    }
    return result;
}

std::size_t Conversation::size() const {
    std::shared_lock lock(mutex_);
    return messages_.size();
}

void Conversation::clear() {
    std::unique_lock lock(mutex_);
    messages_.clear();
}

nlohmann::json Conversation::to_json() const {
    std::shared_lock lock(mutex_);

    nlohmann::json arr = nlohmann::json::array();
    for (const auto& m : messages_) {
        nlohmann::json obj;
        obj["role"]       = m.role;
        obj["content"]    = m.content;
        obj["agent_name"] = m.agent_name;
        obj["timestamp"]  = m.timestamp;
        if (m.tool_call_id) {
            obj["tool_call_id"] = *m.tool_call_id;
        }
        if (m.tool_calls) {
            nlohmann::json tc_arr = nlohmann::json::array();
            for (const auto& tc : *m.tool_calls) {
                tc_arr.push_back({
                    {"id", tc.id},
                    {"function_name", tc.function_name},
                    {"arguments", tc.arguments},
                });
            }
            obj["tool_calls"] = tc_arr;
        }
        arr.push_back(std::move(obj));
    }
    return arr;
}

Conversation Conversation::from_json(const nlohmann::json& j) {
    Conversation conv;
    for (const auto& obj : j) {
        Message m;
        m.role       = obj.value("role", "");
        m.content    = obj.value("content", "");
        m.agent_name = obj.value("agent_name", "");
        m.timestamp  = obj.value("timestamp", "");
        if (obj.contains("tool_call_id")) {
            m.tool_call_id = obj["tool_call_id"].get<std::string>();
        }
        if (obj.contains("tool_calls")) {
            std::vector<ToolCall> tcs;
            for (const auto& tc : obj["tool_calls"]) {
                ToolCall t;
                t.id            = tc.value("id", "");
                t.function_name = tc.value("function_name", "");
                t.arguments     = tc.value("arguments", "");
                tcs.push_back(std::move(t));
            }
            m.tool_calls = std::move(tcs);
        }
        conv.add_message(std::move(m));
    }
    return conv;
}

} // namespace peep
