#pragma once

/// @file web_session_store.hpp
/// @brief Thread-safe map of session_id → WebSession.

#include "config/config.hpp"
#include "http/http_client.hpp"
#include "session/session.hpp"
#include "tools/tool_registry.hpp"
#include "web/web_observer.hpp"

#include <memory>
#include <shared_mutex>
#include <string>
#include <unordered_map>

namespace peep::web {

/// All per-browser-session state.
struct WebSession {
    std::string      id;
    AppConfig        config;          ///< per-session clone, editable via PATCH
    Session          session;         ///< conversation history + metadata
    AsyncHttpClient  http_client;     ///< owns its own io_context threads
    ToolRegistry     tool_registry;

    std::mutex turn_mutex;
    bool       turn_in_progress{false};

    std::shared_ptr<WebObserver> observer;

    explicit WebSession(const std::string& session_id, AppConfig cfg);
    ~WebSession();

    // non-copyable, non-movable (mutex + observer + http_client)
    WebSession(const WebSession&)            = delete;
    WebSession& operator=(const WebSession&) = delete;
};

/// Thread-safe registry of active WebSessions.
class WebSessionStore {
public:
    /// Create a new session from config, return its id.
    std::string create(const AppConfig& base_config);

    /// Look up a session; returns nullptr if not found.
    std::shared_ptr<WebSession> get(const std::string& id) const;

    /// Remove and close a session.
    bool remove(const std::string& id);

    /// Number of active sessions.
    std::size_t size() const;

private:
    mutable std::shared_mutex                                 mutex_;
    std::unordered_map<std::string, std::shared_ptr<WebSession>> sessions_;

    static std::string generate_id();
};

} // namespace peep::web
