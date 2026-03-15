#pragma once

/// @file status_bar.hpp
/// @brief Status bar component displayed at the bottom of the TUI.
///
/// StatusBar shows the currently active agent name, session ID, message count,
/// model name, and any transient status messages (e.g. "Thinking…").

#include <ftxui/component/component.hpp>
#include <memory>
#include <string>

namespace peep {

/// Shared mutable state for the status bar.
struct StatusBarState {
    std::string current_status;   ///< e.g. "Waiting for input", "Agent X is thinking..."
    std::string session_name;     ///< session ID or name
    int         message_count{0}; ///< number of messages in the conversation
    std::string current_model;    ///< model name currently in use
    double      session_cost{0.0}; ///< running total cost in USD for this session
};

/// Create the status bar component.
///
/// @param state  Shared pointer to the mutable status state.
ftxui::Component MakeStatusBar(std::shared_ptr<StatusBarState> state);

/// Legacy overload retained for compilation compatibility.
ftxui::Component MakeStatusBar(const std::string* status_text = nullptr);

} // namespace peep
