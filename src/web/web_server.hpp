#pragma once

/// @file web_server.hpp
/// @brief HTTP routes and SSE dispatch for peep-web.

#include "config/config.hpp"
#include "web/web_session_store.hpp"

#include <httplib.h>

#include <string>

namespace peep::web {

/// Registers all routes on the given httplib::Server and owns the session store.
class WebServer {
public:
    explicit WebServer(const AppConfig& base_config);

    /// Start listening (blocks until stop() is called or an error occurs).
    void listen(const std::string& host, int port);

    /// Bind to any free port and return the port number.  Call listen_after_bind() next.
    int bind_to_any_port(const std::string& host);

    /// Start accepting after bind_to_any_port() (blocks until stop()).
    void listen_after_bind();

    /// True once the server is accepting connections.
    bool is_running() const;

    /// Stop the server.
    void stop();

private:
    AppConfig        base_config_;
    WebSessionStore  store_;
    httplib::Server  svr_;

    void register_routes();

    // -----------------------------------------------------------------------
    // Route handlers
    // -----------------------------------------------------------------------
    void handle_create_session(const httplib::Request&, httplib::Response&);
    void handle_get_session(const httplib::Request&, httplib::Response&);
    void handle_delete_session(const httplib::Request&, httplib::Response&);
    void handle_get_agents(const httplib::Request&, httplib::Response&);
    void handle_patch_agent(const httplib::Request&, httplib::Response&);
    void handle_post_message(const httplib::Request&, httplib::Response&);
    void handle_stream(const httplib::Request&, httplib::Response&);
    void handle_tool_confirm(const httplib::Request&, httplib::Response&);
    void handle_shutdown(const httplib::Request&, httplib::Response&);
};

} // namespace peep::web
