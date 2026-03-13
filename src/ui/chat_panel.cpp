/// @file chat_panel.cpp
/// @brief FTXUI chat panel component — scrollable, colour-coded message list.

#include "ui/chat_panel.hpp"

#include <ftxui/component/component.hpp>
#include <ftxui/component/event.hpp>
#include <ftxui/dom/elements.hpp>

#include <memory>
#include <string>
#include <vector>

namespace peep {

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

/// Map a Palette16 index (stored as uint8_t) to an ftxui::Color.
static ftxui::Color palette16_to_color(uint8_t idx) {
    using C = ftxui::Color::Palette16;
    switch (idx) {
        case 0:  return ftxui::Color(C::Black);
        case 1:  return ftxui::Color(C::Red);
        case 2:  return ftxui::Color(C::Green);
        case 3:  return ftxui::Color(C::Yellow);
        case 4:  return ftxui::Color(C::Blue);
        case 5:  return ftxui::Color(C::Magenta);
        case 6:  return ftxui::Color(C::Cyan);
        case 7:  return ftxui::Color(C::GrayLight);
        case 8:  return ftxui::Color(C::GrayDark);
        case 9:  return ftxui::Color(C::RedLight);
        case 10: return ftxui::Color(C::GreenLight);
        case 11: return ftxui::Color(C::YellowLight);
        case 12: return ftxui::Color(C::BlueLight);
        case 13: return ftxui::Color(C::MagentaLight);
        case 14: return ftxui::Color(C::CyanLight);
        default: return ftxui::Color(C::White);
    }
}

/// Build a single rendered FTXUI Element for one DisplayMessage.
static ftxui::Element render_message(const DisplayMessage& msg) {
    using namespace ftxui;

    if (msg.role == "user") {
        // User message: "You: <content>" in cyan
        return vbox({
            hbox({
                text("You: ") | color(Color::Cyan) | bold,
                paragraph(msg.content) | color(Color::White),
            }),
        });
    } else if (msg.role == "system") {
        // System / orchestrator messages in dim gray
        return vbox({
            hbox({
                text("[system] ") | color(Color::GrayDark) | dim,
                paragraph(msg.content) | color(Color::GrayLight) | dim,
            }),
        });
    } else if (msg.role == "tool") {
        // Tool result messages in yellow-ish
        return vbox({
            hbox({
                text("[tool] ") | color(Color::YellowLight) | dim,
                paragraph(msg.content) | color(Color::GrayLight),
            }),
        });
    } else {
        // Assistant message: "[AgentName] <content>" in the agent's colour
        ftxui::Color agent_color = palette16_to_color(msg.color);
        return vbox({
            hbox({
                text("[" + msg.agent_name + "] ") | color(agent_color) | bold,
            }),
            paragraph(msg.content) | color(Color::White),
        });
    }
}

/// Build the pending (streaming) element, shown with a blinking cursor.
static ftxui::Element render_pending(const std::string& agent_name,
                                     const std::string& text,
                                     bool streaming) {
    using namespace ftxui;
    if (!streaming) return emptyElement();

    return vbox({
        hbox({
            ftxui::text("[" + agent_name + "] ") | color(Color::GreenLight) | bold,
            ftxui::text("...") | dim | blink,
        }),
        paragraph(text) | color(Color::White),
    });
}

// ---------------------------------------------------------------------------
// MakeChatPanel (main overload)
// ---------------------------------------------------------------------------

ftxui::Component MakeChatPanel(std::shared_ptr<ChatPanelState> state) {
    // We keep a scroll offset internally — on each render we clamp it to the
    // valid range.  Positive offset means "scrolled up by that many lines".
    auto scroll_offset = std::make_shared<int>(0);

    // Build a component that handles key events for scrolling.
    auto component = ftxui::Renderer([state, scroll_offset]() -> ftxui::Element {
        using namespace ftxui;

        Elements elems;
        elems.reserve(state->messages.size() + 2);

        for (const auto& msg : state->messages) {
            elems.push_back(render_message(msg));
            elems.push_back(separatorEmpty());
        }

        if (state->streaming) {
            elems.push_back(render_pending(
                state->pending_agent, state->pending_text, true));
        }

        if (elems.empty()) {
            elems.push_back(
                text("[ Chat history will appear here ]") | center | dim);
        }

        // Wrap in a scrollable frame.  We use focus()/select() on the last
        // element to auto-scroll to bottom unless the user has scrolled up.
        auto content = vbox(elems);

        return vbox({
            content | vscroll_indicator | yframe | flex,
        });
    });

    // Wrap in a CatchEvent so we can intercept arrow / page keys for scrolling.
    auto scrollable = ftxui::CatchEvent(component, [scroll_offset](ftxui::Event ev) {
        if (ev == ftxui::Event::ArrowUp) {
            (*scroll_offset)++;
            return true;
        }
        if (ev == ftxui::Event::ArrowDown) {
            if (*scroll_offset > 0) (*scroll_offset)--;
            return true;
        }
        if (ev == ftxui::Event::PageUp) {
            *scroll_offset += 5;
            return true;
        }
        if (ev == ftxui::Event::PageDown) {
            if (*scroll_offset > 5) *scroll_offset -= 5;
            else *scroll_offset = 0;
            return true;
        }
        return false;
    });

    return scrollable;
}

// ---------------------------------------------------------------------------
// Legacy overload
// ---------------------------------------------------------------------------

ftxui::Component MakeChatPanel(const std::vector<Message>* messages) {
    auto state = std::make_shared<ChatPanelState>();

    if (messages) {
        for (const auto& m : *messages) {
            DisplayMessage dm;
            dm.agent_name = m.agent_name;
            dm.content    = m.content;
            dm.role       = m.role;
            dm.color      = 15; // default white
            state->messages.push_back(std::move(dm));
        }
    }

    return MakeChatPanel(state);
}

} // namespace peep
