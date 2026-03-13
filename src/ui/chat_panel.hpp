#pragma once

/// @file chat_panel.hpp
/// @brief Chat history display component for the FTXUI TUI.
///
/// ChatPanel renders the scrollable list of conversation messages, applying
/// per-agent colour coding and word-wrap.

#include "core/types.hpp"

#include <ftxui/component/component.hpp>
#include <string>
#include <vector>

namespace peep {

/// Create the chat panel component.
///
/// The returned ftxui::Component renders all messages stored in @p messages
/// and supports scrolling via keyboard shortcuts.
ftxui::Component MakeChatPanel(const std::vector<Message>* messages = nullptr);

} // namespace peep
