#pragma once

/// @file logger.hpp
/// @brief Per-session HTTP request/response logger.
///
/// Writes numbered request/response pairs into logs/<session_id>/.
/// Thread-safe: next_index() uses an atomic counter; file writes are
/// independent per index so no additional locking is needed.

#include <atomic>
#include <filesystem>
#include <string>

namespace peep {

class RequestLogger {
public:
    RequestLogger() = default;

    /// Create the log directory and enable logging.
    /// @param session_id  Used as the subdirectory name under @p log_dir.
    /// @param log_dir     Base directory (default: "logs", relative to CWD).
    void init(const std::string& session_id, const std::string& log_dir = "logs");

    /// Allocate the next sequential request index (1-based, thread-safe).
    int next_index();

    /// Write @p json to <index>_request.json (pretty-printed).
    void write_request(int index, const std::string& json);

    /// Write @p body to <index>_response.txt.
    void write_response(int index, const std::string& body);

    bool is_open() const { return open_; }

private:
    std::filesystem::path dir_;
    std::atomic<int>      counter_{0};
    bool                  open_{false};
};

} // namespace peep
