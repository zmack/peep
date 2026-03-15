/// @file orchestrator.cpp
/// @brief Implementation of the Orchestrator class.
///
/// The orchestrator asks an LLM (via chat_completion_sync) which agent should
/// speak next, then parses the JSON response to extract the "next_agent" field.

#include "agent/orchestrator.hpp"

#include <future>
#include <regex>
#include <sstream>
#include <stdexcept>
#include <string>

#include <nlohmann/json.hpp>

namespace peep {

Orchestrator::Orchestrator(OrchestratorConfig config)
    : config_(std::move(config)) {}

// ---------------------------------------------------------------------------
// build_prompt
// ---------------------------------------------------------------------------

std::vector<Message> Orchestrator::build_prompt(
    Conversation& conversation,
    const std::vector<AgentConfig>& agents,
    int turns_remaining) const {

    std::vector<Message> msgs;

    // System message: orchestrator meta-instructions + agent list
    {
        std::ostringstream oss;
        oss << config_.system_prompt << "\n\n";
        oss << "Available agents:\n";
        for (const auto& a : agents) {
            oss << "  - " << a.name << ": " << a.description << "\n";
        }

        if (turns_remaining > 0) {
            oss << "\nIMPORTANT: At least " << turns_remaining
                << " more agent turn" << (turns_remaining == 1 ? "" : "s")
                << " are required before you may yield to the user. "
                   "Do NOT output {\"next_agent\": \"user\"} yet.\n";
        }

        oss << "\nRespond with a JSON object containing a single field "
               "\"next_agent\" set to the name of the agent that should "
               "speak next, or \"user\" to yield back to the user.  "
               "Example: {\"next_agent\": \"researcher\"}\n";

        Message sys;
        sys.role    = "system";
        sys.content = oss.str();
        msgs.push_back(std::move(sys));
    }

    // Append recent conversation history (limited to max_history_messages)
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

// ---------------------------------------------------------------------------
// parse_agent_name  (private helper)
// ---------------------------------------------------------------------------

/// Try to extract the "next_agent" string from an LLM response.
/// Strips optional markdown code fences, then tries JSON parse.
/// Falls back to a simple regex if JSON parse fails.
static std::string parse_agent_name(const std::string& raw) {
    // 1. Strip markdown code fences if present
    std::string text = raw;
    {
        // Remove ```json ... ``` or ``` ... ```
        static const std::regex fence_re(R"(```(?:json)?\s*([\s\S]*?)\s*```)");
        std::smatch m;
        if (std::regex_search(text, m, fence_re)) {
            text = m[1].str();
        }
    }

    // 2. Attempt full JSON parse
    try {
        auto j = nlohmann::json::parse(text);
        if (j.is_object() && j.contains("next_agent")) {
            return j["next_agent"].get<std::string>();
        }
    } catch (const nlohmann::json::exception&) {
        // fall through to regex
    }

    // 3. Regex fallback: look for "next_agent": "some_name"
    static const std::regex kv_re(R"(\"next_agent\"\s*:\s*\"([^\"]+)\")");
    std::smatch m2;
    if (std::regex_search(text, m2, kv_re)) {
        return m2[1].str();
    }

    // Could not extract – return empty string (caller will fall back to "user")
    return {};
}

// ---------------------------------------------------------------------------
// decide_next_agent
// ---------------------------------------------------------------------------

std::future<std::string> Orchestrator::decide_next_agent(
    Conversation&                   conversation,
    AsyncHttpClient&                client,
    const std::vector<AgentConfig>& agents,
    int                             turns_remaining) {

    // Build a promise/future so we can post-process the raw LLM response.
    auto promise = std::make_shared<std::promise<std::string>>();
    auto future  = promise->get_future();

    // Build the set of valid agent names for validation later.
    std::vector<std::string> valid_names;
    valid_names.reserve(agents.size());
    for (const auto& a : agents) {
        valid_names.push_back(a.name);
    }

    auto prompt = build_prompt(conversation, agents, turns_remaining);

    // Kick off the async (sync-style) HTTP call and chain a continuation.
    // chat_completion_sync returns a std::future<std::string>; we launch
    // a detached thread to wait on it and then fulfil our outer promise.
    auto raw_future = client.chat_completion_sync(config_.model, prompt, {});

    std::thread([
        prom  = std::move(promise),
        names = std::move(valid_names),
        rf    = std::move(raw_future)
    ]() mutable {
        try {
            std::string raw = rf.get();

            std::string chosen = parse_agent_name(raw);

            // Validate: the chosen name must be in the agent list.
            bool valid = false;
            for (const auto& n : names) {
                if (n == chosen) {
                    valid = true;
                    break;
                }
            }

            if (!valid) {
                // Default: yield back to the user.
                chosen = "user";
            }

            prom->set_value(std::move(chosen));
        } catch (...) {
            prom->set_exception(std::current_exception());
        }
    }).detach();

    return future;
}

} // namespace peep
