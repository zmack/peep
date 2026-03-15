/// @file app.cpp
/// @brief Full implementation of the App class (FTXUI TUI + agent loop).

#include "ui/app.hpp"

#include "backend/conversation_engine.hpp"
#include "ui/chat_panel.hpp"
#include "ui/input_panel.hpp"
#include "ui/status_bar.hpp"

#include <ftxui/component/component.hpp>
#include <ftxui/component/loop.hpp>
#include <ftxui/component/screen_interactive.hpp>
#include <ftxui/dom/elements.hpp>

#include <atomic>
#include <iomanip>
#include <memory>
#include <sstream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace peep {

// ===========================================================================
// App::Impl — also implements IConversationObserver
// ===========================================================================

struct App::Impl : IConversationObserver {
    AppConfig        config;
    Session*         session = nullptr;
    AsyncHttpClient* client  = nullptr;
    ToolRegistry*    tools   = nullptr;

    // UI state shared with FTXUI components
    std::shared_ptr<ChatPanelState>  chat_state;
    std::shared_ptr<StatusBarState>  status_state;
    bool                             input_enabled = true;

    // Thread-safe event queue — background threads push UIEvents here
    MessageQueue<UIEvent> event_queue;

    // FTXUI screen
    ftxui::ScreenInteractive* screen = nullptr;

    std::atomic<bool> quit_flag{false};
    std::mutex        state_mutex;

    // ---------------------------------------------------------------------------
    // Helpers
    // ---------------------------------------------------------------------------

    uint8_t color_for_agent(const std::string& name) const {
        for (const auto& ac : config.agents) {
            if (ac.name == name) return ac.color;
        }
        return 15;
    }

    void push_display_message(DisplayMessage dm) {
        chat_state->messages.push_back(std::move(dm));
        status_state->message_count = static_cast<int>(chat_state->messages.size());
    }

    /// Post a UIEvent and wake the FTXUI event loop.
    void post_and_refresh(UIEvent ev) {
        event_queue.push(std::move(ev));
        if (screen != nullptr) {
            screen->PostEvent(ftxui::Event::Custom);
        }
    }

    std::string model_for_agent(const std::string& name) const {
        if (name == "orchestrator") return config.orchestrator.model;
        for (const auto& ac : config.agents) {
            if (ac.name == name) return ac.model;
        }
        return "";
    }

    // ---------------------------------------------------------------------------
    // IConversationObserver — translate backend events into UIEvents
    // ---------------------------------------------------------------------------

    void on_orchestrator_deciding() override {
        post_and_refresh(UIAgentStarted{"orchestrator"});
    }

    void on_orchestrator_decision(const std::string& agent_name) override {
        post_and_refresh(UIOrchestratorDecision{agent_name, ""});
    }

    void on_agent_started(const std::string& agent_name) override {
        post_and_refresh(UIAgentStarted{agent_name});
    }

    void on_token(const std::string& agent_name, const std::string& token) override {
        post_and_refresh(UITokenEvent{agent_name, token});
    }

    void on_agent_finished(const std::string& agent_name,
                           const std::string& full_response) override {
        post_and_refresh(UIAgentFinished{agent_name, full_response});
    }

    void on_tool_executing(const std::string& tool_name,
                           const std::string& arguments) override {
        post_and_refresh(UIToolMessage{
            "Executing: " + tool_name + "(" + arguments + ")", 3});
    }

    void on_tool_result(const std::string& result) override {
        post_and_refresh(UIToolMessage{"Result: " + result, 2});
    }

    void on_usage(const std::string& agent_name, const UsageStats& usage) override {
        post_and_refresh(UIUsageEvent{agent_name, usage});
    }

    bool on_tool_confirm(const std::string& tool_name,
                         const std::string& arguments) override {
        // Block the background thread and prompt on stderr.
        // (Runs outside the FTXUI event loop, so we write directly to stderr.)
        std::cerr << "\n[confirm] Run tool '" << tool_name
                  << "' with args: " << arguments << " ? [y/N] " << std::flush;
        std::string answer;
        std::getline(std::cin, answer);
        return !answer.empty() && (answer[0] == 'y' || answer[0] == 'Y');
    }

    void on_yield_to_user() override {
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
    }

    void on_error(const std::string& message) override {
        post_and_refresh(UIError{message});
        std::lock_guard<std::mutex> lk(state_mutex);
        input_enabled = true;
    }

    // ---------------------------------------------------------------------------
    // process_events — drain queue and update UI state (main thread only)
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
        status_state->current_status = "Streaming from " + e.agent_name + "...";
    }

    void handle_event(UIAgentStarted& e) {
        chat_state->pending_agent = e.agent_name;
        chat_state->pending_text.clear();
        chat_state->streaming   = true;
        chat_state->auto_scroll = true;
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
        chat_state->streaming        = false;
        status_state->current_status = "Waiting for input";
    }

    void handle_event(UIError& e) {
        DisplayMessage dm;
        dm.agent_name = "error";
        dm.content    = e.message;
        dm.role       = "system";
        dm.color      = 1;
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
        dm.color = 8;
        push_display_message(std::move(dm));
    }

    void handle_event(UIUserMessage& e) {
        DisplayMessage dm;
        dm.agent_name = "user";
        dm.content    = e.content;
        dm.role       = "user";
        dm.color      = 6;
        push_display_message(std::move(dm));
        status_state->current_status = "Orchestrator deciding...";
    }

    void handle_event(UIToolMessage& e) {
        if (e.content.empty()) return;
        DisplayMessage dm;
        dm.agent_name = "tool";
        dm.content    = e.content;
        dm.role       = "tool";
        dm.color      = e.color;
        push_display_message(std::move(dm));
    }

    void handle_event(UIUsageEvent& e) {
        // Update running session cost in status bar
        status_state->session_cost += e.usage.cost;

        // Show per-turn cost as a dim system message (skip orchestrator noise)
        if (e.agent_name != "orchestrator" && e.usage.cost > 0.0) {
            std::ostringstream oss;
            oss << std::fixed << std::setprecision(4) << e.usage.cost;
            DisplayMessage dm;
            dm.agent_name = "system";
            dm.content    = "$" + oss.str() + "  (" +
                            std::to_string(e.usage.prompt_tokens) + " in / " +
                            std::to_string(e.usage.completion_tokens) + " out)";
            dm.role  = "system";
            dm.color = 8; // gray
            push_display_message(std::move(dm));
        }
    }

    // ---------------------------------------------------------------------------
    // handle_user_message
    // ---------------------------------------------------------------------------

    void handle_user_message(const std::string& text) {
        Message msg;
        msg.role       = "user";
        msg.content    = text;
        msg.agent_name = "user";
        session->add_message(msg);

        post_and_refresh(UIUserMessage{text});

        {
            std::lock_guard<std::mutex> lk(state_mutex);
            input_enabled = false;
        }

        std::thread([this] {
            try {
                ConversationEngine engine{config, *session, *client, *tools, *this};
                engine.run_turn();
            } catch (const std::exception& ex) {
                on_error(std::string("Agent loop error: ") + ex.what());
            } catch (...) {
                on_error("Agent loop: unknown error");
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
                dm.color      = 2;
                chat_state->messages.push_back(std::move(dm));
            } catch (const std::exception& ex) {
                DisplayMessage dm;
                dm.agent_name = "system";
                dm.content    = std::string("Save failed: ") + ex.what();
                dm.role       = "system";
                dm.color      = 1;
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
                dm.color      = 3;
                chat_state->messages.push_back(std::move(dm));
                return;
            }
            try {
                *session = Session::load(path);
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
                dm.color      = 2;
                chat_state->messages.push_back(std::move(dm));
            } catch (const std::exception& ex) {
                DisplayMessage dm;
                dm.agent_name = "system";
                dm.content    = std::string("Load failed: ") + ex.what();
                dm.role       = "system";
                dm.color      = 1;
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
            dm.color      = 6;
            chat_state->messages.push_back(std::move(dm));
            return;
        }

        if (cmd == "/clear") {
            session->conversation().clear();
            chat_state->messages.clear();
            chat_state->pending_text.clear();
            chat_state->streaming        = false;
            status_state->message_count  = 0;
            return;
        }

        DisplayMessage dm;
        dm.agent_name = "system";
        dm.content    = "Unknown command: " + cmd +
                        "\nAvailable: /quit, /save [path], /load <path>, /agents, /clear";
        dm.role  = "system";
        dm.color = 3;
        chat_state->messages.push_back(std::move(dm));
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

    impl_->chat_state   = std::make_shared<ChatPanelState>();
    impl_->status_state = std::make_shared<StatusBarState>();

    impl_->status_state->session_name   = session.id();
    impl_->status_state->current_status = "Waiting for input";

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

    im->screen = [] {
        struct ScreenHolder {
            ftxui::ScreenInteractive s = ftxui::ScreenInteractive::Fullscreen();
        };
        auto* holder = new ScreenHolder{};
        return &holder->s;
    }();

    auto chat  = MakeChatPanel(im->chat_state);
    auto input = MakeInputPanel(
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

    auto with_keys = ftxui::CatchEvent(renderer, [im](ftxui::Event ev) {
        if (ev == ftxui::Event::Custom) {
            im->process_events();
            return false;
        }
        return false;
    });

    im->screen->Loop(with_keys);
}

} // namespace peep
