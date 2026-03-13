/// @file app.cpp
/// @brief Full implementation of the App class (FTXUI TUI + agent loop).

#include "ui/app.hpp"

#include "agent/agent.hpp"
#include "agent/conversation.hpp"
#include "agent/orchestrator.hpp"
#include "ui/chat_panel.hpp"
#include "ui/input_panel.hpp"
#include "ui/status_bar.hpp"

#include <ftxui/component/component.hpp>
#include <ftxui/component/loop.hpp>
#include <ftxui/component/screen_interactive.hpp>
#include <ftxui/dom/elements.hpp>

#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace peep {

// ===========================================================================
// App::Impl
// ===========================================================================

struct App::Impl {
    AppConfig        config;
    Session*         session   = nullptr;
    AsyncHttpClient* client    = nullptr;
    ToolRegistry*    tools     = nullptr;

    // Agent objects (constructed lazily from config)
    std::unique_ptr<Orchestrator>           orchestrator;
    std::unordered_map<std::string, Agent>  agents;

    // UI state shared with FTXUI components
    std::shared_ptr<ChatPanelState>   chat_state;
    std::shared_ptr<StatusBarState>   status_state;
    bool                              input_enabled = true;

    // Thread-safe event queue — background threads push UIEvents here
    MessageQueue<UIEvent> event_queue;

    // FTXUI screen — heap-allocated via raw new because ScreenInteractive is
    // not movable after its fields are initialised.
    ftxui::ScreenInteractive* screen = nullptr;

    // Whether the application should exit
    std::atomic<bool> quit_flag{false};

    // Protect input_enabled from concurrent reads/writes
    std::mutex state_mutex;

    // ---------------------------------------------------------------------------
    // Helpers
    // ---------------------------------------------------------------------------

    /// Collect all AgentConfig objects.
    std::vector<AgentConfig> agent_configs() const {
        std::vector<AgentConfig> v;
        v.reserve(agents.size());
        for (const auto& [_, agent] : agents) {
            v.push_back(agent.config());
        }
        return v;
    }

    /// Map agent name -> color index (for DisplayMessage).
    uint8_t color_for_agent(const std::string& name) const {
        for (const auto& ac : config.agents) {
            if (ac.name == name) return ac.color;
        }
        return 15; // default white
    }

    /// Add a DisplayMessage to chat_state (call from UI thread or with lock).
    void push_display_message(DisplayMessage dm) {
        chat_state->messages.push_back(std::move(dm));
        status_state->message_count = static_cast<int>(chat_state->messages.size());
    }

    /// Post a UIEvent and wake up the FTXUI event loop.
    /// We use PostEvent(Event::Custom) because it writes to the *event* channel
    /// that RunOnce() blocks on.  screen->Post(Task) writes to a separate task
    /// channel that does NOT unblock the blocking select() inside RunOnce().
    void post_and_refresh(UIEvent ev) {
        event_queue.push(std::move(ev));
        if (screen != nullptr) {
            screen->PostEvent(ftxui::Event::Custom);
        }
    }

    // ---------------------------------------------------------------------------
    // process_events — drain the queue and update UI state
    // ---------------------------------------------------------------------------
    void process_events() {
        auto events = event_queue.drain();
        for (auto& ev : events) {
            std::visit([this](auto&& e) { handle_event(std::forward<decltype(e)>(e)); }, ev);
        }
    }

    void handle_event(UITokenEvent& e) {
        chat_state->pending_agent = e.agent_name;
        chat_state->pending_text += e.token;
        chat_state->streaming    = true;
        status_state->current_status =
            "Streaming from " + e.agent_name + "...";
    }

    void handle_event(UIAgentStarted& e) {
        chat_state->pending_agent = e.agent_name;
        chat_state->pending_text.clear();
        chat_state->streaming    = true;
        chat_state->auto_scroll  = true;   // snap to bottom for new response
        status_state->current_status = e.agent_name + " is thinking...";
        status_state->current_model  = model_for_agent(e.agent_name);
    }

    void handle_event(UIAgentFinished& e) {
        DisplayMessage dm;
        dm.agent_name = e.agent_name;
        dm.content    = e.full_response;
        dm.role       = "assistant";
        dm.color      = color_for_agent(e.agent_name);
        push_display_message(std::move(dm));

        chat_state->pending_agent.clear();
        chat_state->pending_text.clear();
        chat_state->streaming = false;
        status_state->current_status = "Waiting for input";
    }

    void handle_event(UIError& e) {
        DisplayMessage dm;
        dm.agent_name = "error";
        dm.content    = e.message;
        dm.role       = "system";
        dm.color      = 1; // red
        push_display_message(std::move(dm));

        chat_state->streaming = false;
        {
            std::lock_guard<std::mutex> lk(state_mutex);
            input_enabled = true;
        }
        status_state->current_status = "Error occurred";
    }

    void handle_event(UIOrchestratorDecision& e) {
        DisplayMessage dm;
        dm.agent_name = "orchestrator";
        dm.content    = "[Orchestrator] Next: " + e.agent_name +
                        (e.reason.empty() ? "" : " (" + e.reason + ")");
        dm.role  = "system";
        dm.color = 8; // gray dark
        push_display_message(std::move(dm));
    }

    void handle_event(UIUserMessage& e) {
        DisplayMessage dm;
        dm.agent_name = "user";
        dm.content    = e.content;
        dm.role       = "user";
        dm.color      = 6; // cyan
        push_display_message(std::move(dm));
        status_state->current_status = "Orchestrator deciding...";
    }

    void handle_event(UIToolMessage& e) {
        DisplayMessage dm;
        dm.agent_name = "tool";
        dm.content    = e.content;
        dm.role       = "tool";
        dm.color      = e.color;
        push_display_message(std::move(dm));
    }

    // ---------------------------------------------------------------------------
    // handle_user_message
    // ---------------------------------------------------------------------------
    void handle_user_message(const std::string& text) {
        // 1. Add message to session
        Message msg;
        msg.role       = "user";
        msg.content    = text;
        msg.agent_name = "user";
        session->add_message(msg);

        // 2. Post UI event
        post_and_refresh(UIUserMessage{text});

        // 3. Disable input
        {
            std::lock_guard<std::mutex> lk(state_mutex);
            input_enabled = false;
        }

        // 4. Run agent turn in background
        std::thread([this] {
            try {
                run_agent_turn();
            } catch (const std::exception& ex) {
                post_and_refresh(UIError{std::string("Agent loop error: ") + ex.what()});
                std::lock_guard<std::mutex> lk(state_mutex);
                input_enabled = true;
            } catch (...) {
                post_and_refresh(UIError{"Agent loop: unknown error"});
                std::lock_guard<std::mutex> lk(state_mutex);
                input_enabled = true;
            }
        }).detach();
    }

    // ---------------------------------------------------------------------------
    // handle_slash_command
    // ---------------------------------------------------------------------------
    void handle_slash_command(const std::string& cmd) {
        if (cmd == "/quit" || cmd == "/exit") {
            if (screen != nullptr) screen->Exit();
            return;
        }

        if (cmd.rfind("/save", 0) == 0) {
            std::string path = cmd.size() > 6 ? cmd.substr(6) : "session.json";
            try {
                session->save(path);
                DisplayMessage dm;
                dm.agent_name = "system";
                dm.content    = "Session saved to: " + path;
                dm.role       = "system";
                dm.color      = 2; // green
                chat_state->messages.push_back(std::move(dm));
            } catch (const std::exception& ex) {
                DisplayMessage dm;
                dm.agent_name = "system";
                dm.content    = std::string("Save failed: ") + ex.what();
                dm.role       = "system";
                dm.color      = 1; // red
                chat_state->messages.push_back(std::move(dm));
            }
            return;
        }

        if (cmd.rfind("/load", 0) == 0) {
            std::string path = cmd.size() > 6 ? cmd.substr(6) : "";
            if (path.empty()) {
                DisplayMessage dm;
                dm.agent_name = "system";
                dm.content    = "Usage: /load <path>";
                dm.role       = "system";
                dm.color      = 3; // yellow
                chat_state->messages.push_back(std::move(dm));
                return;
            }
            try {
                *session = Session::load(path);
                // Rebuild display messages from loaded history
                chat_state->messages.clear();
                for (const auto& m : session->conversation().get_history()) {
                    DisplayMessage dm;
                    dm.agent_name = m.agent_name;
                    dm.content    = m.content;
                    dm.role       = m.role;
                    dm.color      = color_for_agent(m.agent_name);
                    chat_state->messages.push_back(std::move(dm));
                }
                status_state->message_count =
                    static_cast<int>(chat_state->messages.size());
                DisplayMessage dm;
                dm.agent_name = "system";
                dm.content    = "Session loaded from: " + path;
                dm.role       = "system";
                dm.color      = 2; // green
                chat_state->messages.push_back(std::move(dm));
            } catch (const std::exception& ex) {
                DisplayMessage dm;
                dm.agent_name = "system";
                dm.content    = std::string("Load failed: ") + ex.what();
                dm.role       = "system";
                dm.color      = 1; // red
                chat_state->messages.push_back(std::move(dm));
            }
            return;
        }

        if (cmd == "/agents") {
            std::string list = "Available agents:\n";
            for (const auto& ac : config.agents) {
                list += "  - " + ac.name + ": " + ac.description + "\n";
            }
            DisplayMessage dm;
            dm.agent_name = "system";
            dm.content    = list;
            dm.role       = "system";
            dm.color      = 6; // cyan
            chat_state->messages.push_back(std::move(dm));
            return;
        }

        if (cmd == "/clear") {
            session->conversation().clear();
            chat_state->messages.clear();
            chat_state->pending_text.clear();
            chat_state->streaming = false;
            status_state->message_count = 0;
            return;
        }

        // Unknown command
        DisplayMessage dm;
        dm.agent_name = "system";
        dm.content    = "Unknown command: " + cmd +
                        "\nAvailable: /quit, /save [path], /load <path>, /agents, /clear";
        dm.role  = "system";
        dm.color = 3; // yellow
        chat_state->messages.push_back(std::move(dm));
    }

    // ---------------------------------------------------------------------------
    // run_agent_turn — called on a background thread
    // ---------------------------------------------------------------------------
    void run_agent_turn() {
        // Build the agent config list for the orchestrator
        auto a_configs = agent_configs();
        if (a_configs.empty()) {
            post_and_refresh(UIError{"No agents configured."});
            std::lock_guard<std::mutex> lk(state_mutex);
            input_enabled = true;
            return;
        }

        // Loop instead of recursing so we don't overflow the stack over many turns.
        while (true) {
            // 1. Post "orchestrator deciding" status
            post_and_refresh(UIAgentStarted{"orchestrator"});

            // 2. Ask the orchestrator which agent should go next
            std::string chosen;
            try {
                auto fut = orchestrator->decide_next_agent(
                    session->conversation(), *client, a_configs);
                chosen = fut.get();
            } catch (const std::exception& ex) {
                post_and_refresh(UIError{std::string("Orchestrator error: ") + ex.what()});
                {
                    std::lock_guard<std::mutex> lk(state_mutex);
                    input_enabled = true;
                }
                return;
            }

            if (chosen == "user" || chosen.empty()) {
                // Yield back to the user
                post_and_refresh(UIAgentFinished{"orchestrator", ""});
                {
                    std::lock_guard<std::mutex> lk(state_mutex);
                    input_enabled = true;
                }
                if (screen != nullptr) {
                    screen->Post(ftxui::Task{[this] {
                        status_state->current_status = "Waiting for input";
                    }});
                }
                return;
            }

            // 3. Notify of orchestrator decision
            post_and_refresh(UIOrchestratorDecision{chosen, ""});

            // 4. Check the agent exists
            auto it = agents.find(chosen);
            if (it == agents.end()) {
                post_and_refresh(UIError{"Orchestrator chose unknown agent: " + chosen});
                {
                    std::lock_guard<std::mutex> lk(state_mutex);
                    input_enabled = true;
                }
                return;
            }
            Agent& agent = it->second;

            // 5. Notify UI that the agent is starting
            post_and_refresh(UIAgentStarted{chosen});

            // 6. Accumulate tool calls and full response during streaming
            std::string full_response;
            std::vector<ToolCall> pending_tool_calls;

            // We use a promise/future to wait for the stream to finish.
            auto done_promise = std::make_shared<std::promise<void>>();
            auto done_future  = done_promise->get_future();

            auto tool_calls_buf = std::make_shared<std::unordered_map<std::string, ToolCall>>();
            auto response_buf   = std::make_shared<std::string>();

            agent.generate_response(
                session->conversation(),
                *client,
                config.tools,
                [this, chosen, tool_calls_buf, response_buf,
                 prom = done_promise](StreamEvent ev) mutable {

                    try {
                        if (std::holds_alternative<TokenDelta>(ev)) {
                            const auto& td = std::get<TokenDelta>(ev);
                            *response_buf += td.content;
                            post_and_refresh(UITokenEvent{chosen, td.content});

                        } else if (std::holds_alternative<ToolCallDelta>(ev)) {
                            const auto& tcd = std::get<ToolCallDelta>(ev);
                            auto& tc = (*tool_calls_buf)[tcd.id];
                            tc.id            = tcd.id;
                            if (!tcd.name.empty()) tc.function_name = tcd.name;
                            tc.arguments += tcd.arguments_chunk;

                        } else if (std::holds_alternative<StreamDone>(ev)) {
                            try { prom->set_value(); } catch (...) {}

                        } else if (std::holds_alternative<StreamError>(ev)) {
                            const auto& se = std::get<StreamError>(ev);
                            post_and_refresh(UIError{se.message});
                            try { prom->set_value(); } catch (...) {}
                        }
                    } catch (...) {
                        // Prevent any exception from escaping into the Asio thread.
                        try { prom->set_value(); } catch (...) {}
                    }
                });

            // Wait for stream to complete
            done_future.wait();

            full_response = *response_buf;

            // 7. Collect tool calls from the buffer
            for (auto& [id, tc] : *tool_calls_buf) {
                pending_tool_calls.push_back(std::move(tc));
            }

            // 8. Build the assistant message and add to session
            {
                Message assistant_msg;
                assistant_msg.role       = "assistant";
                assistant_msg.content    = full_response;
                assistant_msg.agent_name = chosen;
                if (!pending_tool_calls.empty()) {
                    assistant_msg.tool_calls = pending_tool_calls;
                }
                session->add_message(std::move(assistant_msg));
            }

            // 9. Notify UI that agent finished
            post_and_refresh(UIAgentFinished{chosen, full_response});

            // 10. Handle tool calls if any
            if (!pending_tool_calls.empty()) {
                handle_tool_calls(chosen, pending_tool_calls);
            }

            // Loop back to ask the orchestrator what to do next.
        }
    }

    // ---------------------------------------------------------------------------
    // handle_tool_calls — execute tools and add result messages
    // ---------------------------------------------------------------------------
    void handle_tool_calls(const std::string& agent_name,
                           const std::vector<ToolCall>& calls) {
        for (const auto& tc : calls) {
            // Route display through the event queue so the FTXUI main thread
            // is the only writer to chat_state->messages.
            post_and_refresh(UIToolMessage{
                "Executing: " + tc.function_name + "(" + tc.arguments + ")", 3});

            std::string result;
            try {
                auto fut = tools->execute_tool(tc.function_name, tc.arguments);
                result   = fut.get();
            } catch (const std::exception& ex) {
                result = std::string("Tool error: ") + ex.what();
            }

            // Add tool result message to session
            Message tool_msg;
            tool_msg.role        = "tool";
            tool_msg.content     = result;
            tool_msg.agent_name  = agent_name;
            tool_msg.tool_call_id = tc.id;
            session->add_message(std::move(tool_msg));

            post_and_refresh(UIToolMessage{"Result: " + result, 2});
        }
    }

    // ---------------------------------------------------------------------------
    // model_for_agent
    // ---------------------------------------------------------------------------
    std::string model_for_agent(const std::string& name) const {
        if (name == "orchestrator") return config.orchestrator.model;
        for (const auto& ac : config.agents) {
            if (ac.name == name) return ac.model;
        }
        return "";
    }
};

// ===========================================================================
// App — public interface
// ===========================================================================

App::App(AppConfig config, Session& session, AsyncHttpClient& client, ToolRegistry& tools)
    : impl_(std::make_unique<Impl>()) {
    impl_->config  = std::move(config);
    impl_->session = &session;
    impl_->client  = &client;
    impl_->tools   = &tools;

    // Initialise shared UI state
    impl_->chat_state   = std::make_shared<ChatPanelState>();
    impl_->status_state = std::make_shared<StatusBarState>();

    impl_->status_state->session_name   = session.id();
    impl_->status_state->current_status = "Waiting for input";

    // Construct the orchestrator
    impl_->orchestrator =
        std::make_unique<Orchestrator>(impl_->config.orchestrator);

    // Construct agent objects from config
    for (const auto& ac : impl_->config.agents) {
        impl_->agents.emplace(ac.name, Agent{ac});
    }

    // Pre-populate chat from existing session messages
    for (const auto& m : session.conversation().get_history()) {
        DisplayMessage dm;
        dm.agent_name = m.agent_name;
        dm.content    = m.content;
        dm.role       = m.role;
        dm.color      = impl_->color_for_agent(m.agent_name);
        impl_->chat_state->messages.push_back(std::move(dm));
    }
    impl_->status_state->message_count =
        static_cast<int>(impl_->chat_state->messages.size());
}

App::~App() = default;

void App::post_event(UIEvent event) {
    impl_->event_queue.push(std::move(event));
}

void App::run() {
    Impl* im = impl_.get();

    // Construct ScreenInteractive via operator new + factory
    // (it has a private constructor but public factory functions returning by value;
    //  we use a helper lambda to get a pointer to it on the heap).
    im->screen = [] {
        // This is a tricky situation: we can't copy or move ScreenInteractive,
        // but the factory function returns by value (copy elision/NRVO applies).
        // We store it as a local and take its address won't work either.
        // The only portable solution: use Loop which only needs a pointer.
        // We'll create a "screen holder" struct containing ScreenInteractive by value.
        struct ScreenHolder {
            ftxui::ScreenInteractive s = ftxui::ScreenInteractive::Fullscreen();
        };
        auto* holder = new ScreenHolder{};
        return &holder->s;
    }();

    // Build UI components
    auto chat   = MakeChatPanel(im->chat_state);
    auto input  = MakeInputPanel(
        [im](const std::string& text) {
            if (text.empty()) return;
            if (text[0] == '/') {
                im->handle_slash_command(text);
            } else {
                im->handle_user_message(text);
            }
        },
        &im->input_enabled);
    auto status = MakeStatusBar(im->status_state);

    // Compose layout: chat (flex) + separator + status + separator + input
    auto layout = ftxui::Container::Vertical({chat, input});

    auto renderer = ftxui::Renderer(layout, [&] {
        return ftxui::vbox({
            chat->Render()   | ftxui::flex,
            ftxui::separator(),
            status->Render(),
            ftxui::separator(),
            input->Render(),
        });
    });

    // Event::Custom is posted by post_and_refresh() to wake the event loop
    // from background threads.  We drain the UIEvent queue here so the
    // component tree is up-to-date before FTXUI redraws.
    auto with_keys = ftxui::CatchEvent(renderer, [im](ftxui::Event ev) {
        if (ev == ftxui::Event::Custom) {
            im->process_events();
            return false; // let FTXUI redraw normally
        }
        return false;
    });

    // Hand off to the standard FTXUI loop.  RunOnce() blocks on the event
    // channel and wakes up whenever PostEvent(Custom) is called from a
    // background thread, so no manual sleep/polling is needed.
    im->screen->Loop(with_keys);
}

} // namespace peep
