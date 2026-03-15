/// @file conversation_engine.cpp
/// @brief Implementation of ConversationEngine — the UI-free agent-turn loop.

#include "backend/conversation_engine.hpp"

#include <algorithm>
#include <future>
#include <string>
#include <unordered_map>
#include <vector>

namespace peep {

// ---------------------------------------------------------------------------
// Construction
// ---------------------------------------------------------------------------

ConversationEngine::ConversationEngine(const AppConfig&       config,
                                       Session&               session,
                                       AsyncHttpClient&       client,
                                       ToolRegistry&          tools,
                                       IConversationObserver& observer)
    : config_(config)
    , session_(session)
    , client_(client)
    , tools_(tools)
    , observer_(observer)
    , orchestrator_(std::make_unique<Orchestrator>(config.orchestrator))
{
    for (const auto& ac : config_.agents) {
        agents_.emplace(ac.name, Agent{ac});
    }
}

// ---------------------------------------------------------------------------
// run_turn
// ---------------------------------------------------------------------------

void ConversationEngine::run_turn() {
    // Collect agent configs for the orchestrator
    std::vector<AgentConfig> a_configs;
    a_configs.reserve(agents_.size());
    for (const auto& [_, agent] : agents_) {
        a_configs.push_back(agent.config());
    }

    if (a_configs.empty()) {
        observer_.on_error("No agents configured.");
        return;
    }

    const int min_turns = config_.orchestrator.min_agent_turns;
    int turns_completed = 0;
    int yield_retries   = 0;

    while (true) {
        // 1. Notify observer that the orchestrator is deciding
        observer_.on_orchestrator_deciding();

        // 2. Ask orchestrator which agent speaks next
        const int turns_remaining = std::max(0, min_turns - turns_completed);
        std::string chosen;
        try {
            auto fut = orchestrator_->decide_next_agent(
                session_.conversation(), client_, a_configs, turns_remaining);
            auto [name, orch_usage] = fut.get();
            chosen = std::move(name);
            observer_.on_usage("orchestrator", orch_usage);
        } catch (const std::exception& ex) {
            observer_.on_error(std::string("Orchestrator error: ") + ex.what());
            return;
        }

        // 3. Yield back to user if orchestrator says so — but only after min_turns
        if (chosen == "user" || chosen.empty()) {
            if (turns_completed < min_turns) {
                // Orchestrator ignored the "don't yield yet" instruction.
                // Retry once; if it yields again, pick an agent ourselves so we
                // don't burn more API calls.
                if (++yield_retries == 1) {
                    continue;
                }
                // Pick the agent that has spoken least recently (round-robin fallback)
                chosen = a_configs[turns_completed % a_configs.size()].name;
                yield_retries = 0;
            } else {
                observer_.on_yield_to_user();
                return;
            }
        } else {
            yield_retries = 0;
        }

        // 4. Notify of decision
        observer_.on_orchestrator_decision(chosen);

        // 5. Find the agent
        auto it = agents_.find(chosen);
        if (it == agents_.end()) {
            observer_.on_error("Orchestrator chose unknown agent: " + chosen);
            return;
        }
        Agent& agent = it->second;

        // 6. Notify that agent is starting
        observer_.on_agent_started(chosen);

        // 7. Stream the agent's response
        auto done_promise  = std::make_shared<std::promise<void>>();
        auto done_future   = done_promise->get_future();
        auto tool_calls_buf = std::make_shared<std::unordered_map<std::string, ToolCall>>();
        auto response_buf   = std::make_shared<std::string>();
        auto usage_buf      = std::make_shared<UsageStats>();

        agent.generate_response(
            session_.conversation(),
            client_,
            config_.tools,
            a_configs,
            [this, chosen, tool_calls_buf, response_buf, usage_buf,
             prom = done_promise](StreamEvent ev) mutable {
                try {
                    if (std::holds_alternative<TokenDelta>(ev)) {
                        const auto& td = std::get<TokenDelta>(ev);
                        *response_buf += td.content;
                        observer_.on_token(chosen, td.content);

                    } else if (std::holds_alternative<ToolCallDelta>(ev)) {
                        const auto& tcd = std::get<ToolCallDelta>(ev);
                        auto& tc = (*tool_calls_buf)[tcd.id];
                        tc.id = tcd.id;
                        if (!tcd.name.empty()) tc.function_name = tcd.name;
                        tc.arguments += tcd.arguments_chunk;

                    } else if (std::holds_alternative<StreamUsage>(ev)) {
                        *usage_buf = std::get<StreamUsage>(ev).stats;

                    } else if (std::holds_alternative<StreamDone>(ev)) {
                        try { prom->set_value(); } catch (...) {}

                    } else if (std::holds_alternative<StreamError>(ev)) {
                        const auto& se = std::get<StreamError>(ev);
                        observer_.on_error(se.message);
                        try { prom->set_value(); } catch (...) {}
                    }
                } catch (...) {
                    try { prom->set_value(); } catch (...) {}
                }
            });

        done_future.wait();

        const std::string full_response = *response_buf;

        // 8. Collect tool calls
        std::vector<ToolCall> pending_tool_calls;
        for (auto& [id, tc] : *tool_calls_buf) {
            pending_tool_calls.push_back(std::move(tc));
        }

        // 9. Persist the assistant message
        {
            Message assistant_msg;
            assistant_msg.role       = "assistant";
            assistant_msg.content    = full_response;
            assistant_msg.agent_name = chosen;
            if (!pending_tool_calls.empty()) {
                assistant_msg.tool_calls = pending_tool_calls;
            }
            session_.add_message(std::move(assistant_msg));
        }

        // 10. Notify that agent finished + report usage
        observer_.on_agent_finished(chosen, full_response);
        observer_.on_usage(chosen, *usage_buf);

        ++turns_completed;

        // 11. Handle tool calls
        if (!pending_tool_calls.empty()) {
            handle_tool_calls(chosen, pending_tool_calls);
        }

        // Loop back to orchestrator
    }
}

// ---------------------------------------------------------------------------
// handle_tool_calls
// ---------------------------------------------------------------------------

void ConversationEngine::handle_tool_calls(const std::string&          agent_name,
                                            const std::vector<ToolCall>& calls) {
    for (const auto& tc : calls) {
        // Check confirmation requirement
        auto tool_cfg = tools_.find_tool(tc.function_name);
        if (tool_cfg && tool_cfg->confirm_before_execute) {
            if (!observer_.on_tool_confirm(tc.function_name, tc.arguments)) {
                // Skipped — add a tool result message so the model knows
                Message skip_msg;
                skip_msg.role         = "tool";
                skip_msg.content      = "Tool execution was declined by the user.";
                skip_msg.agent_name   = agent_name;
                skip_msg.tool_call_id = tc.id;
                session_.add_message(std::move(skip_msg));
                observer_.on_tool_result("Tool execution was declined by the user.");
                continue;
            }
        }

        observer_.on_tool_executing(tc.function_name, tc.arguments);

        std::string result;
        try {
            auto fut = tools_.execute_tool(tc.function_name, tc.arguments);
            result   = fut.get();
        } catch (const std::exception& ex) {
            result = std::string("Tool error: ") + ex.what();
        }

        Message tool_msg;
        tool_msg.role         = "tool";
        tool_msg.content      = result;
        tool_msg.agent_name   = agent_name;
        tool_msg.tool_call_id = tc.id;
        session_.add_message(std::move(tool_msg));

        observer_.on_tool_result(result);
    }
}

// ---------------------------------------------------------------------------
// color_for_agent
// ---------------------------------------------------------------------------

uint8_t ConversationEngine::color_for_agent(const std::string& name) const {
    for (const auto& ac : config_.agents) {
        if (ac.name == name) return ac.color;
    }
    return 15;
}

} // namespace peep
