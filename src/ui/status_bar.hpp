#pragma once

/// @file status_bar.hpp
/// @brief Status bar component displayed at the bottom of the TUI.
///
/// StatusBar shows the currently active agent name, session ID, and any
/// transient status messages (e.g. "Thinking…", "Tool executing…").

#include <ftxui/component/component.hpp>
#include <string>

namespace peep {

/// Create the status bar component.
///
/// @param status_text  Optional pointer to a string that will be rendered in
///                     the status bar.  If nullptr a static placeholder is used.
ftxui::Component MakeStatusBar(const std::string* status_text = nullptr);

} // namespace peep
