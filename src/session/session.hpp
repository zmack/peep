#pragma once

/// @file session.hpp
/// @brief Persistent user session — wraps a Conversation plus metadata
///        (unique ID, creation timestamp, config path) and provides
///        serialisation/deserialisation to/from JSON files on disk.

#include "agent/conversation.hpp"
#include "core/types.hpp"

#include <string>

namespace peep {

/// A named, persistent conversation session.
class Session {
public:
    /// Create a new session with a freshly generated UUID-style ID.
    Session();

    /// Create a new session and record the config file path that was used
    /// to launch the application.
    explicit Session(const std::string& config_path);

    // Movable but not copyable (Conversation contains a std::shared_mutex).
    Session(Session&&) noexcept;
    Session& operator=(Session&&) noexcept;
    Session(const Session&)            = delete;
    Session& operator=(const Session&) = delete;

    /// Append a message to the session's conversation.
    void add_message(Message msg);

    /// Non-const access to the underlying conversation (for in-place mutation).
    Conversation& conversation();

    /// Const access to the underlying conversation.
    const Conversation& conversation() const;

    /// Persist the session to a JSON file at @p path.
    void save(const std::string& path) const;

    /// Load a session from a JSON file previously created by save().
    static Session load(const std::string& path);

    /// Unique session identifier (generated at construction).
    [[nodiscard]] const std::string& id() const;

    /// ISO-8601 creation timestamp.
    [[nodiscard]] const std::string& created_at() const;

private:
    std::string  id_;
    std::string  created_at_;
    std::string  config_path_;
    Conversation conversation_;
};

} // namespace peep
