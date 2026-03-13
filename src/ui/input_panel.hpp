#pragma once

/// @file input_panel.hpp
/// @brief Single-line (and eventually multi-line) text input component.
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
/// @param on_submit  Called with the submitted text when the user presses Enter.
ftxui::Component MakeInputPanel(std::function<void(const std::string&)> on_submit);

} // namespace peep
