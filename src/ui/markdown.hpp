#pragma once

/// @file markdown.hpp
/// @brief Lightweight Markdown → FTXUI element renderer.

#include <ftxui/dom/elements.hpp>
#include <string>

namespace peep {

/// Render a Markdown string as an FTXUI Element.
///
/// Supported syntax:
///   - Fenced code blocks  (``` ... ```)
///   - ATX headers         (# / ## / ###)
///   - Bullet lists        (- or * at line start)
///   - Numbered lists      (1. 2. …)
///   - Horizontal rules    (--- / ***)
///   - Inline bold         (**text**)
///   - Inline code         (`text`)
///   - Plain paragraphs    (word-wrapped)
ftxui::Element render_markdown(const std::string& text);

} // namespace peep
