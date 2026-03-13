/// @file status_bar.cpp
/// @brief Stub implementation of the status bar FTXUI component.

#include "ui/status_bar.hpp"

#include <ftxui/component/component.hpp>
#include <ftxui/dom/elements.hpp>

namespace peep {

ftxui::Component MakeStatusBar(const std::string* status_text) {
    return ftxui::Renderer([status_text] {
        std::string text = status_text ? *status_text : "peep — ready";
        return ftxui::hbox({
            ftxui::text(" " + text + " ") | ftxui::color(ftxui::Color::GrayLight),
        }) | ftxui::bgcolor(ftxui::Color::GrayDark);
    });
}

} // namespace peep
