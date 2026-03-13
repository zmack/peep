/// @file status_bar.cpp
/// @brief FTXUI status bar component.

#include "ui/status_bar.hpp"

#include <ftxui/component/component.hpp>
#include <ftxui/dom/elements.hpp>

#include <memory>
#include <string>

namespace peep {

// ---------------------------------------------------------------------------
// MakeStatusBar (main overload)
// ---------------------------------------------------------------------------

ftxui::Component MakeStatusBar(std::shared_ptr<StatusBarState> state) {
    return ftxui::Renderer([state] {
        using namespace ftxui;

        std::string status = state->current_status.empty()
                                 ? "Ready"
                                 : state->current_status;

        Elements parts;
        parts.push_back(text(" " + status + " ") | color(Color::White));
        parts.push_back(separator());
        parts.push_back(text(" Session: " + state->session_name + " ")
                        | color(Color::GrayLight));
        parts.push_back(separator());
        parts.push_back(text(" Messages: " + std::to_string(state->message_count) + " ")
                        | color(Color::GrayLight));
        if (!state->current_model.empty()) {
            parts.push_back(separator());
            parts.push_back(text(" Model: " + state->current_model + " ")
                            | color(Color::GrayLight));
        }

        return hbox(parts) | bgcolor(Color::GrayDark);
    });
}

// ---------------------------------------------------------------------------
// Legacy overload
// ---------------------------------------------------------------------------

ftxui::Component MakeStatusBar(const std::string* status_text) {
    auto state = std::make_shared<StatusBarState>();
    if (status_text) {
        state->current_status = *status_text;
    } else {
        state->current_status = "peep — ready";
    }
    return MakeStatusBar(state);
}

} // namespace peep
