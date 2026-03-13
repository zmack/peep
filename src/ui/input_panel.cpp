/// @file input_panel.cpp
/// @brief Stub implementation of the input panel FTXUI component.

#include "ui/input_panel.hpp"

#include <ftxui/component/component.hpp>
#include <ftxui/dom/elements.hpp>
#include <memory>
#include <string>

namespace peep {

ftxui::Component MakeInputPanel(std::function<void(const std::string&)> on_submit) {
    // Use a shared string so the lambda captures work
    auto input_text = std::make_shared<std::string>();

    ftxui::InputOption opts;
    opts.on_enter = [input_text, on_submit_cb = std::move(on_submit)]() mutable {
        if (on_submit_cb) {
            on_submit_cb(*input_text);
        }
        input_text->clear();
    };

    auto input = ftxui::Input(input_text.get(), "Type a message...", opts);

    return ftxui::Renderer(input, [input, input_text] {
        return ftxui::hbox({
            ftxui::text("> "),
            input->Render() | ftxui::flex,
        });
    });
}

} // namespace peep
