/// @file markdown.cpp
/// @brief Lightweight Markdown → FTXUI element renderer.

#include "ui/markdown.hpp"

#include <ftxui/dom/elements.hpp>

#include <cctype>
#include <sstream>
#include <string>
#include <vector>

namespace peep {

using namespace ftxui;

// ---------------------------------------------------------------------------
// Inline span parser
// ---------------------------------------------------------------------------
// Scans a single line for **bold** and `code` markers and returns a list of
// styled text elements.  Lines with no markers get a single paragraph()
// element so they word-wrap correctly.

static bool has_inline_markers(const std::string& line) {
    return line.find("**") != std::string::npos ||
           line.find('`')  != std::string::npos;
}

static Elements parse_inline(const std::string& line) {
    Elements spans;
    std::size_t i = 0;
    std::string buf;

    auto flush = [&] {
        if (!buf.empty()) {
            spans.push_back(text(buf));
            buf.clear();
        }
    };

    while (i < line.size()) {
        // **bold**
        if (i + 1 < line.size() && line[i] == '*' && line[i + 1] == '*') {
            flush();
            i += 2;
            auto end = line.find("**", i);
            if (end != std::string::npos) {
                spans.push_back(text(line.substr(i, end - i)) | bold);
                i = end + 2;
            } else {
                buf += "**"; // unmatched — treat literally
            }
            continue;
        }

        // `inline code`
        if (line[i] == '`') {
            flush();
            i++;
            auto end = line.find('`', i);
            if (end != std::string::npos) {
                spans.push_back(
                    text(line.substr(i, end - i)) | color(Color::YellowLight));
                i = end + 1;
            } else {
                buf += '`';
            }
            continue;
        }

        buf += line[i++];
    }

    flush();
    if (spans.empty()) spans.push_back(text(""));
    return spans;
}

// ---------------------------------------------------------------------------
// Code-block renderer
// ---------------------------------------------------------------------------

static Element render_code_block(const std::string& lang,
                                 const std::vector<std::string>& lines) {
    Elements elems;

    if (!lang.empty()) {
        elems.push_back(
            text(" " + lang + " ") | color(Color::GrayDark) | dim);
    }

    for (const auto& ln : lines) {
        elems.push_back(hbox({
            text("│ ") | color(Color::GrayDark),
            text(ln)   | color(Color::GreenLight),
        }));
    }

    return vbox(std::move(elems));
}

// ---------------------------------------------------------------------------
// render_markdown
// ---------------------------------------------------------------------------

Element render_markdown(const std::string& md) {
    Elements blocks;

    std::istringstream stream(md);
    std::string line;

    bool                     in_code = false;
    std::string              code_lang;
    std::vector<std::string> code_lines;

    auto flush_code = [&] {
        if (!code_lines.empty() || !code_lang.empty()) {
            blocks.push_back(render_code_block(code_lang, code_lines));
        }
        code_lines.clear();
        code_lang.clear();
    };

    while (std::getline(stream, line)) {
        // ── Code fence ───────────────────────────────────────────────────
        if (line.size() >= 3 && line.substr(0, 3) == "```") {
            if (in_code) {
                flush_code();
                in_code = false;
            } else {
                code_lang = line.substr(3);
                // strip trailing whitespace from language tag
                while (!code_lang.empty() &&
                       std::isspace(static_cast<unsigned char>(code_lang.back()))) {
                    code_lang.pop_back();
                }
                in_code = true;
            }
            continue;
        }

        if (in_code) {
            code_lines.push_back(line);
            continue;
        }

        // ── Empty line ───────────────────────────────────────────────────
        if (line.empty()) {
            blocks.push_back(separatorEmpty());
            continue;
        }

        // ── Horizontal rule ──────────────────────────────────────────────
        if (line == "---" || line == "***" || line == "___") {
            blocks.push_back(separator());
            continue;
        }

        // ── ATX header  # / ## / ### ─────────────────────────────────────
        if (line[0] == '#') {
            std::size_t level = 0;
            while (level < line.size() && line[level] == '#') ++level;
            std::string content = line.substr(level);
            if (!content.empty() && content[0] == ' ') content = content.substr(1);

            Color hcolor = (level == 1) ? Color::CyanLight
                         : (level == 2) ? Color::BlueLight
                                        : Color::White;
            blocks.push_back(text(content) | bold | color(hcolor));
            continue;
        }

        // ── Bullet list  - item  or  * item ─────────────────────────────
        if ((line[0] == '-' || line[0] == '*') &&
            line.size() > 1 && line[1] == ' ') {

            std::string item = line.substr(2);
            Elements row;
            row.push_back(text("  • ") | color(Color::GrayLight));
            if (has_inline_markers(item)) {
                for (auto& s : parse_inline(item)) row.push_back(s);
            } else {
                row.push_back(text(item));
            }
            blocks.push_back(hbox(std::move(row)));
            continue;
        }

        // ── Numbered list  1. item ───────────────────────────────────────
        if (std::isdigit(static_cast<unsigned char>(line[0]))) {
            auto dot = line.find(". ");
            if (dot != std::string::npos) {
                std::string num  = line.substr(0, dot + 1);
                std::string item = line.substr(dot + 2);
                Elements row;
                row.push_back(text("  " + num + " ") | color(Color::GrayLight));
                if (has_inline_markers(item)) {
                    for (auto& s : parse_inline(item)) row.push_back(s);
                } else {
                    row.push_back(text(item));
                }
                blocks.push_back(hbox(std::move(row)));
                continue;
            }
        }

        // ── Regular text ─────────────────────────────────────────────────
        // Lines with inline markers use hbox (no wrap but styled).
        // Plain lines use paragraph() so they word-wrap to the panel width.
        if (has_inline_markers(line)) {
            blocks.push_back(hbox(parse_inline(line)));
        } else {
            blocks.push_back(paragraph(line));
        }
    }

    // Unclosed code block — render whatever we have
    if (in_code) flush_code();

    if (blocks.empty()) return text("");
    return vbox(std::move(blocks));
}

} // namespace peep
