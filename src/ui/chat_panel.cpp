/// @file chat_panel.cpp
/// @brief FTXUI chat panel component — scrollable, colour-coded message list.

#include "ui/chat_panel.hpp"
#include "ui/markdown.hpp"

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
        // Assistant message: "[AgentName] <content>" in the agent's colour,
        // body rendered as Markdown.
        ftxui::Color agent_color = palette16_to_color(msg.color);
        return vbox({
            hbox({
                text("[" + msg.agent_name + "] ") | color(agent_color) | bold,
            }),
            render_markdown(msg.content),
        });
    }
}

/// Build the in-progress streaming element: agent header, accumulated text,
/// and a blinking block cursor at the end.
static ftxui::Element render_pending(const std::string& agent_name,
                                     const std::string& content) {
    using namespace ftxui;
    return vbox({
        hbox({
            ftxui::text("[" + agent_name + "] ") | color(Color::GreenLight) | bold,
        }),
        render_markdown(content + "█"),
    });
}

// ---------------------------------------------------------------------------
// MakeChatPanel (main overload)
// ---------------------------------------------------------------------------

ftxui::Component MakeChatPanel(std::shared_ptr<ChatPanelState> state) {
    auto component = ftxui::Renderer([state]() -> ftxui::Element {
        using namespace ftxui;

        // Build one Element per message plus the in-progress streaming block.
        // We track the index of the element that should be focused for scrolling.
        Elements elems;
        elems.reserve(state->messages.size() * 2 + 2);

        for (const auto& msg : state->messages) {
            elems.push_back(render_message(msg));
            elems.push_back(separatorEmpty());
        }

        if (state->streaming) {
            elems.push_back(render_pending(state->pending_agent, state->pending_text));
        }

        if (elems.empty()) {
            return text("[ Chat history will appear here ]") | center | dim | flex;
        }

        // Apply focus() to the last real element so yframe auto-scrolls to it
        // whenever auto_scroll is enabled.  The user can disable this by
        // scrolling up (which clears auto_scroll in the key handler below).
        if (state->auto_scroll && !elems.empty()) {
            elems.back() = elems.back() | focus;
        }

        return vbox(std::move(elems)) | vscroll_indicator | yframe | flex;
    });

    // Arrow / page keys: scroll up disables auto-scroll; scrolling all the
    // way back down re-enables it.
    auto scrollable = ftxui::CatchEvent(component, [state](ftxui::Event ev) {
        if (ev == ftxui::Event::ArrowUp || ev == ftxui::Event::PageUp) {
            state->auto_scroll = false;
            return false;  // let yframe handle the actual pixel scroll
        }
        if (ev == ftxui::Event::ArrowDown || ev == ftxui::Event::PageDown) {
            // Re-enable auto-scroll on explicit down — yframe will jump to bottom.
            state->auto_scroll = true;
            return false;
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
