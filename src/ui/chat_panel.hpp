#pragma once

/// @file chat_panel.hpp
/// @brief Chat history display component for the FTXUI TUI.
///
/// ChatPanel renders the scrollable list of conversation messages, applying
/// per-agent colour coding and word-wrap.

#include "core/types.hpp"

#include <ftxui/component/component.hpp>
#include <memory>
#include <string>
#include <vector>

namespace peep {

/// A single finalized message displayed in the chat panel.
struct DisplayMessage {
    std::string agent_name;
    std::string content;
    std::string role;   ///< "user", "assistant", "system", "tool"
    uint8_t     color;  ///< ftxui::Color::Palette16 index
};

/// Shared mutable state for the chat panel.
struct ChatPanelState {
    std::vector<DisplayMessage> messages;  ///< finalized messages
    std::string pending_agent;             ///< currently streaming agent name
    std::string pending_text;              ///< accumulated streaming text
    bool        streaming   = false;
    bool        auto_scroll = true;        ///< follow new content; cleared on manual scroll-up
};

/// Create the chat panel component.
///
/// @param state  Shared pointer to the mutable chat state.  The component
///               reads from this on every render; the App updates it from
///               the event-processing loop.
ftxui::Component MakeChatPanel(std::shared_ptr<ChatPanelState> state);

/// Legacy overload retained for compilation compatibility.
ftxui::Component MakeChatPanel(const std::vector<Message>* messages = nullptr);

} // namespace peep
