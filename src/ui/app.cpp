/// @file app.cpp
/// @brief Stub implementation of the App class.

#include "ui/app.hpp"

#include "ui/chat_panel.hpp"
#include "ui/input_panel.hpp"
#include "ui/status_bar.hpp"

#include <ftxui/component/screen_interactive.hpp>

namespace peep {

struct App::Impl {
    AppConfig       config;
    Session*        session;
    AsyncHttpClient* client;
    ToolRegistry*   tools;
    MessageQueue<UIEvent> event_queue;
};

App::App(AppConfig config, Session& session, AsyncHttpClient& client, ToolRegistry& tools)
    : impl_(std::make_unique<Impl>()) {
    impl_->config  = std::move(config);
    impl_->session = &session;
    impl_->client  = &client;
    impl_->tools   = &tools;
}

App::~App() = default;

void App::run() {
    // TODO: build FTXUI component tree and start event loop
    // For the stub, we just show a placeholder screen

    auto screen = ftxui::ScreenInteractive::Fullscreen();

    auto chat   = MakeChatPanel();
    auto input  = MakeInputPanel([](const std::string&) {});
    auto status = MakeStatusBar();

    // Compose a simple vertical layout
    auto layout = ftxui::Container::Vertical({chat, input});

    auto renderer = ftxui::Renderer(layout, [&] {
        return ftxui::vbox({
            chat->Render() | ftxui::flex,
            ftxui::separator(),
            status->Render(),
            ftxui::separator(),
            input->Render(),
        });
    });

    screen.Loop(renderer);
}

void App::post_event(UIEvent event) {
    impl_->event_queue.push(std::move(event));
}

} // namespace peep
