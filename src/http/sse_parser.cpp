/// @file sse_parser.cpp
/// @brief Incremental SSE parser implementation.

#include "http/sse_parser.hpp"

#include <string>

namespace peep {

static const char kNewline = '\012'; // '\n'
static const char kCarriageReturn = '\015'; // '\r'

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------

void SSEParser::feed(const std::string& chunk) {
    buffer_ += chunk;

    // Process all complete lines (terminated by newline)
    std::size_t pos = 0;
    while (true) {
        auto nl = buffer_.find(kNewline, pos);
        if (nl == std::string::npos) {
            break;
        }
        std::string line = buffer_.substr(pos, nl - pos);
        // Strip trailing CR for CRLF line endings
        if (!line.empty() && line.back() == kCarriageReturn) {
            line.pop_back();
        }
        process_line(line);
        pos = nl + 1;
    }
    // Keep only the unprocessed tail
    buffer_ = buffer_.substr(pos);
}

std::vector<SSEEvent> SSEParser::get_events() {
    std::vector<SSEEvent> result;
    result.swap(events_);
    return result;
}

bool SSEParser::is_done() const {
    return done_;
}

// ---------------------------------------------------------------------------
// Private helpers
// ---------------------------------------------------------------------------

void SSEParser::process_line(const std::string& line) {
    if (line.empty()) {
        // Empty line = event boundary - dispatch if we have data
        dispatch_event();
        return;
    }

    // Comment line
    if (line[0] == ':') {
        return;
    }

    // Split "field: value" or "field"
    auto colon = line.find(':');
    std::string field;
    std::string value;
    if (colon == std::string::npos) {
        field = line;
    } else {
        field = line.substr(0, colon);
        value = line.substr(colon + 1);
        // Strip a single leading space per spec
        if (!value.empty() && value[0] == ' ') {
            value = value.substr(1);
        }
    }

    if (field == "event") {
        current_event_type_ = value;
    } else if (field == "data") {
        if (!current_data_.empty()) {
            current_data_ += kNewline;
        }
        current_data_ += value;
        if (value == "[DONE]") {
            done_ = true;
        }
    }
    // id and retry fields are ignored for now
}

void SSEParser::dispatch_event() {
    if (current_data_.empty()) {
        return;
    }
    SSEEvent ev;
    ev.event = current_event_type_;
    ev.data  = current_data_;
    events_.push_back(std::move(ev));
    current_event_type_.clear();
    current_data_.clear();
}

} // namespace peep
