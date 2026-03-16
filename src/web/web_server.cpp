/// @file web_server.cpp

#include "web/web_server.hpp"
#include "web/embedded_ui.hpp"
#include "backend/conversation_engine.hpp"

#include <nlohmann/json.hpp>

#include <thread>

namespace peep::web {

using json = nlohmann::json;

// ---------------------------------------------------------------------------
// Construction
// ---------------------------------------------------------------------------

WebServer::WebServer(const AppConfig& base_config)
    : base_config_(base_config)
{
    register_routes();
}

// ---------------------------------------------------------------------------
// Listen / stop
// ---------------------------------------------------------------------------

void WebServer::listen(const std::string& host, int port) {
    svr_.listen(host.c_str(), port);
}

int WebServer::bind_to_any_port(const std::string& host) {
    return svr_.bind_to_any_port(host.c_str());
}

void WebServer::listen_after_bind() {
    svr_.listen_after_bind();
}

bool WebServer::is_running() const {
    return svr_.is_running();
}

void WebServer::stop() {
    svr_.stop();
}

// ---------------------------------------------------------------------------
// Route registration
// ---------------------------------------------------------------------------

void WebServer::register_routes() {
    // Serve the embedded SPA
    svr_.Get("/", [](const httplib::Request&, httplib::Response& res) {
        res.set_content(kEmbeddedUI, "text/html; charset=utf-8");
    });

    // Sessions
    svr_.Post("/api/sessions", [this](const httplib::Request& req, httplib::Response& res) {
        handle_create_session(req, res);
    });
    svr_.Get(R"(/api/sessions/([^/]+))",
             [this](const httplib::Request& req, httplib::Response& res) {
        handle_get_session(req, res);
    });
    svr_.Delete(R"(/api/sessions/([^/]+))",
                [this](const httplib::Request& req, httplib::Response& res) {
        handle_delete_session(req, res);
    });

    // Agents
    svr_.Get(R"(/api/sessions/([^/]+)/agents)",
             [this](const httplib::Request& req, httplib::Response& res) {
        handle_get_agents(req, res);
    });
    svr_.Patch(R"(/api/sessions/([^/]+)/agents/([^/]+))",
               [this](const httplib::Request& req, httplib::Response& res) {
        handle_patch_agent(req, res);
    });

    // Messages
    svr_.Post(R"(/api/sessions/([^/]+)/messages)",
              [this](const httplib::Request& req, httplib::Response& res) {
        handle_post_message(req, res);
    });

    // SSE stream
    svr_.Get(R"(/api/sessions/([^/]+)/stream)",
             [this](const httplib::Request& req, httplib::Response& res) {
        handle_stream(req, res);
    });

    // Tool confirmation
    svr_.Post(R"(/api/sessions/([^/]+)/tool-confirm)",
              [this](const httplib::Request& req, httplib::Response& res) {
        handle_tool_confirm(req, res);
    });

    // Graceful shutdown (for testing)
    svr_.Post("/api/shutdown", [this](const httplib::Request& req, httplib::Response& res) {
        handle_shutdown(req, res);
    });
}

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

namespace {

void json_ok(httplib::Response& res, const json& body) {
    res.status = 200;
    res.set_content(body.dump(), "application/json");
}

void json_created(httplib::Response& res, const json& body) {
    res.status = 201;
    res.set_content(body.dump(), "application/json");
}

void json_error(httplib::Response& res, int status, const std::string& msg) {
    res.status = status;
    res.set_content(json{{"error", msg}}.dump(), "application/json");
}

} // namespace

// ---------------------------------------------------------------------------
// Route handlers
// ---------------------------------------------------------------------------

void WebServer::handle_create_session(const httplib::Request& /*req*/,
                                      httplib::Response& res) {
    const std::string id = store_.create(base_config_);
    json_created(res, {{"id", id}});
}

void WebServer::handle_get_session(const httplib::Request& req,
                                   httplib::Response& res) {
    const std::string id = req.matches[1].str();
    auto ws = store_.get(id);
    if (!ws) { json_error(res, 404, "session not found"); return; }

    std::lock_guard lock(ws->turn_mutex);
    json_ok(res, {{"id", id}, {"turn_in_progress", ws->turn_in_progress}});
}

void WebServer::handle_delete_session(const httplib::Request& req,
                                      httplib::Response& res) {
    const std::string id = req.matches[1].str();
    if (!store_.remove(id)) { json_error(res, 404, "session not found"); return; }
    res.status = 204;
}

void WebServer::handle_get_agents(const httplib::Request& req,
                                  httplib::Response& res) {
    const std::string id = req.matches[1].str();
    auto ws = store_.get(id);
    if (!ws) { json_error(res, 404, "session not found"); return; }

    json agents = json::array();
    for (const auto& ac : ws->config.agents) {
        agents.push_back({{"name", ac.name},
                          {"description", ac.description},
                          {"system_prompt", ac.system_prompt},
                          {"model", ac.model}});
    }
    json_ok(res, agents);
}

void WebServer::handle_patch_agent(const httplib::Request& req,
                                   httplib::Response& res) {
    const std::string session_id = req.matches[1].str();
    const std::string agent_name = req.matches[2].str();

    auto ws = store_.get(session_id);
    if (!ws) { json_error(res, 404, "session not found"); return; }

    {
        std::lock_guard lock(ws->turn_mutex);
        if (ws->turn_in_progress) {
            json_error(res, 409, "turn in progress");
            return;
        }
    }

    json body;
    try { body = json::parse(req.body); }
    catch (...) { json_error(res, 400, "invalid JSON"); return; }

    for (auto& ac : ws->config.agents) {
        if (ac.name == agent_name) {
            if (body.contains("system_prompt"))
                ac.system_prompt = body["system_prompt"].get<std::string>();
            if (body.contains("description"))
                ac.description = body["description"].get<std::string>();
            if (body.contains("model"))
                ac.model = body["model"].get<std::string>();
            json_ok(res, {{"name", ac.name}, {"system_prompt", ac.system_prompt}});
            return;
        }
    }
    json_error(res, 404, "agent not found");
}

void WebServer::handle_post_message(const httplib::Request& req,
                                    httplib::Response& res) {
    const std::string id = req.matches[1].str();
    auto ws = store_.get(id);
    if (!ws) { json_error(res, 404, "session not found"); return; }

    json body;
    try { body = json::parse(req.body); }
    catch (...) { json_error(res, 400, "invalid JSON"); return; }

    if (!body.contains("content")) {
        json_error(res, 400, "missing 'content'");
        return;
    }

    {
        std::lock_guard lock(ws->turn_mutex);
        if (ws->turn_in_progress) {
            json_error(res, 409, "turn in progress");
            return;
        }
        ws->turn_in_progress = true;
    }

    // Add user message to session
    Message msg;
    msg.role       = "user";
    msg.content    = body["content"].get<std::string>();
    msg.agent_name = "user";
    ws->session.add_message(msg);

    // Run the engine turn on a detached thread
    std::thread([ws]() {
        try {
            ConversationEngine engine{ws->config, ws->session,
                                      ws->http_client, ws->tool_registry,
                                      *ws->observer};
            engine.run_turn();
        } catch (const std::exception& e) {
            ws->observer->on_error(e.what());
        }
        ws->observer->on_yield_to_user();

        std::lock_guard lock(ws->turn_mutex);
        ws->turn_in_progress = false;
    }).detach();

    res.status = 202;
    res.set_content(json{{"status", "accepted"}}.dump(), "application/json");
}

void WebServer::handle_stream(const httplib::Request& req,
                              httplib::Response& res) {
    const std::string id = req.matches[1].str();
    auto ws = store_.get(id);
    if (!ws) { json_error(res, 404, "session not found"); return; }

    uint64_t last_seq = 0;
    if (req.has_param("last_seq")) {
        try { last_seq = std::stoull(req.get_param_value("last_seq")); }
        catch (...) {}
    }

    // Capture a reference to the current observer at the time the connection opens.
    // A new observer is installed per turn, but the SSE connection lives longer.
    // We keep a weak pointer and re-resolve each iteration.
    auto observer_weak = std::weak_ptr<WebObserver>(ws->observer);

    res.set_header("Cache-Control", "no-cache");
    res.set_header("X-Accel-Buffering", "no");

    res.set_chunked_content_provider(
        "text/event-stream",
        [ws, last_seq, observer_weak](std::size_t /*offset*/,
                                      httplib::DataSink& sink) mutable -> bool {
            // Resolve the current observer (may be replaced per turn)
            auto obs = ws->observer;
            if (!obs) return false;

            auto events = obs->wait_for_events(last_seq);
            if (events.empty()) return false;  // closed

            for (const auto& ev : events) {
                std::string chunk =
                    "id: " + std::to_string(ev.seq) + "\n"
                    "event: " + ev.event + "\n"
                    "data: " + ev.data + "\n\n";
                if (!sink.write(chunk.c_str(), chunk.size())) return false;
                last_seq = ev.seq;
            }
            return true;
        }
    );
}

void WebServer::handle_shutdown(const httplib::Request& /*req*/,
                                httplib::Response& res) {
    res.status = 200;
    res.set_content(json{{"ok", true}}.dump(), "application/json");
    // Stop the server after the response is sent
    svr_.stop();
}

void WebServer::handle_tool_confirm(const httplib::Request& req,
                                    httplib::Response& res) {
    const std::string id = req.matches[1].str();
    auto ws = store_.get(id);
    if (!ws) { json_error(res, 404, "session not found"); return; }

    json body;
    try { body = json::parse(req.body); }
    catch (...) { json_error(res, 400, "invalid JSON"); return; }

    const std::string tool_name = body.value("tool_name", "");
    const bool allow = body.value("allow", false);

    ws->observer->resolve_tool_confirm(tool_name, allow);
    json_ok(res, {{"ok", true}});
}

} // namespace peep::web
