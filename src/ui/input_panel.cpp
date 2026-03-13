/// @file input_panel.cpp
/// @brief FTXUI input panel component — text input with slash-command support.

#include "ui/input_panel.hpp"

#include <ftxui/component/component.hpp>
#include <ftxui/component/component_options.hpp>
#include <ftxui/dom/elements.hpp>

#include <memory>
#include <string>

namespace peep {

ftxui::Component MakeInputPanel(
    std::function<void(const std::string&)> on_submit,
    const bool* input_enabled) {

    // Shared text buffer so both the Input component and the Renderer can
    // access it via shared_ptr (avoids dangling pointer issues).
    auto input_text = std::make_shared<std::string>();

    ftxui::InputOption opts;
    opts.multiline  = false;
    opts.on_enter = [input_text, cb = std::move(on_submit), input_enabled]() mutable {
        // Check if input is currently enabled
        bool enabled = (input_enabled == nullptr) || (*input_enabled);
        if (!enabled) return;
        if (input_text->empty()) return;

        if (cb) {
            cb(*input_text);
        }
        input_text->clear();
    };

    auto input_component = ftxui::Input(input_text.get(), "", opts);

    // Wrap the input component in a Renderer that applies visual styling and
    // handles the disabled state.
    auto renderer = ftxui::Renderer(input_component, [input_component, input_text, input_enabled] {
        using namespace ftxui;

        bool enabled = (input_enabled == nullptr) || (*input_enabled);

        if (!enabled) {
            // Show a grayed-out placeholder while agents are thinking.
            return hbox({
                text(" > ") | color(Color::GrayDark),
                text("Agents are thinking...") | color(Color::GrayDark) | dim,
            }) | borderRounded;
        }

        return hbox({
            text(" > ") | color(Color::GreenLight) | bold,
            input_component->Render() | flex,
        }) | borderRounded;
    });

    return renderer;
}

} // namespace peep
