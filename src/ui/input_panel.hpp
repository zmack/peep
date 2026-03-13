#pragma once

/// @file input_panel.hpp
/// @brief Single-line text input component for the FTXUI TUI.
///
/// InputPanel provides the user input area at the bottom of the TUI.
/// It handles slash-command recognition (/quit, /save, /load, /agents,
/// /clear) and fires an on_submit callback with the final text.

#include <ftxui/component/component.hpp>
#include <functional>
#include <string>

namespace peep {

/// Create the input panel component.
///
/// @param on_submit     Called with the submitted text when Enter is pressed.
///                      Slash commands (text starting with '/') are passed
///                      as-is; the App layer handles routing.
/// @param input_enabled Pointer to a bool — when false the input is disabled
///                      and shows a "Agents are thinking..." placeholder.
///                      May be nullptr (treated as always enabled).
ftxui::Component MakeInputPanel(
    std::function<void(const std::string&)> on_submit,
    const bool* input_enabled = nullptr);

} // namespace peep
