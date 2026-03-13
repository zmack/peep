/// @file chat_panel.cpp
/// @brief Stub implementation of the chat panel FTXUI component.

#include "ui/chat_panel.hpp"

#include <ftxui/component/component.hpp>
#include <ftxui/dom/elements.hpp>

namespace peep {

ftxui::Component MakeChatPanel(const std::vector<Message>* /*messages*/) {
    // Stub: render a placeholder element
    return ftxui::Renderer([] {
        return ftxui::vbox({
            ftxui::text("[ Chat history will appear here ]") | ftxui::center,
        }) | ftxui::flex;
    });
}

} // namespace peep
