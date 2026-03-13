#pragma once

/// @file sse_parser.hpp
/// @brief Incremental Server-Sent Events (SSE) parser.
///
/// Feed raw HTTP body chunks into SSEParser; retrieve parsed SSEEvent objects
/// as they become available.  Handles partial lines and multi-line data fields.

#include <string>
#include <vector>

namespace peep {

/// A single parsed Server-Sent Event.
struct SSEEvent {
    std::string event; ///< Value of the "event:" field (may be empty)
    std::string data;  ///< Value of the "data:" field (accumulated across lines)
};

/// Incremental SSE parser.
///
/// Feed() accumulates raw bytes; get_events() returns and clears the internal
/// buffer of fully parsed events.
class SSEParser {
public:
    SSEParser() = default;

    /// Append a raw chunk of bytes from the HTTP response body.
    void feed(const std::string& chunk);

    /// Return all fully parsed events accumulated since the last call, then
    /// clear the internal event buffer.
    std::vector<SSEEvent> get_events();

    /// Returns true once the "[DONE]" SSE sentinel has been encountered.
    [[nodiscard]] bool is_done() const;

private:
    std::string           buffer_;  ///< Accumulates partial lines
    std::vector<SSEEvent> events_;  ///< Fully parsed events waiting to be consumed
    bool                  done_{false};

    // Current event being assembled from field lines
    std::string current_event_type_;
    std::string current_data_;

    void process_line(const std::string& line);
    void dispatch_event();
};

} // namespace peep
