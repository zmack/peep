/// @file test_web_server.cpp
/// @brief Integration tests for WebServer HTTP routes.
///
/// Each test fixture starts the server on a free OS-assigned port, runs the
/// test via httplib::Client, then stops the server.

#include "web/web_server.hpp"
#include "core/types.hpp"

#include <catch2/catch_test_macros.hpp>
#include <httplib.h>
#include <nlohmann/json.hpp>

#include <chrono>
#include <string>
#include <thread>

using peep::AgentConfig;
using peep::AppConfig;
using peep::OrchestratorConfig;
using peep::web::WebServer;
using json = nlohmann::json;

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

static AppConfig make_test_config() {
    AppConfig cfg;
    cfg.api_key  = "test-key";
    cfg.base_url = "https://openrouter.ai/api/v1";

    AgentConfig agent;
    agent.name          = "assistant";
    agent.description   = "A helpful assistant";
    agent.system_prompt = "You are helpful.";
    agent.model         = "openai/gpt-4o-mini";
    cfg.agents.push_back(agent);

    OrchestratorConfig orch;
    orch.model         = "openai/gpt-4o-mini";
    orch.system_prompt = "Pick the next agent.";
    cfg.orchestrator   = orch;

    return cfg;
}

/// RAII server fixture: binds to a free port, starts accepting in a thread.
struct ServerFixture {
    WebServer   server;
    int         port{-1};
    std::thread thread;

    ServerFixture()
        : server(make_test_config())
    {
        port   = server.bind_to_any_port("127.0.0.1");
        thread = std::thread([this] { server.listen_after_bind(); });
        while (!server.is_running())
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }

    ~ServerFixture() {
        server.stop();
        if (thread.joinable()) thread.join();
    }

    httplib::Client client() const {
        return httplib::Client("127.0.0.1", port);
    }

    /// POST /api/sessions and return the session id.
    std::string create_session() {
        auto cli = client();
        auto res = cli.Post("/api/sessions");
        REQUIRE(res != nullptr);
        REQUIRE(res->status == 201);
        return json::parse(res->body)["id"].get<std::string>();
    }
};

// ---------------------------------------------------------------------------
// Static assets
// ---------------------------------------------------------------------------

TEST_CASE("WebServer - GET / returns HTML", "[web_server]") {
    ServerFixture f;
    auto cli = f.client();
    auto res = cli.Get("/");
    REQUIRE(res != nullptr);
    CHECK(res->status == 200);
    CHECK(res->get_header_value("Content-Type").find("text/html") != std::string::npos);
    CHECK(res->body.find("<!DOCTYPE html>") != std::string::npos);
}

// ---------------------------------------------------------------------------
// Session lifecycle
// ---------------------------------------------------------------------------

TEST_CASE("WebServer - POST /api/sessions creates session", "[web_server]") {
    ServerFixture f;
    auto cli = f.client();
    auto res = cli.Post("/api/sessions");
    REQUIRE(res != nullptr);
    CHECK(res->status == 201);
    auto body = json::parse(res->body);
    CHECK(body.contains("id"));
    CHECK(!body["id"].get<std::string>().empty());
}

TEST_CASE("WebServer - GET /api/sessions/:id returns session info", "[web_server]") {
    ServerFixture f;
    const std::string id = f.create_session();

    auto cli = f.client();
    auto res = cli.Get("/api/sessions/" + id);
    REQUIRE(res != nullptr);
    CHECK(res->status == 200);
    auto body = json::parse(res->body);
    CHECK(body["id"] == id);
    CHECK(body.contains("turn_in_progress"));
}

TEST_CASE("WebServer - GET /api/sessions/:id returns 404 for unknown id", "[web_server]") {
    ServerFixture f;
    auto cli = f.client();
    auto res = cli.Get("/api/sessions/no-such-session");
    REQUIRE(res != nullptr);
    CHECK(res->status == 404);
}

TEST_CASE("WebServer - DELETE /api/sessions/:id returns 204", "[web_server]") {
    ServerFixture f;
    const std::string id = f.create_session();

    auto cli = f.client();
    auto res = cli.Delete("/api/sessions/" + id);
    REQUIRE(res != nullptr);
    CHECK(res->status == 204);

    // Subsequent GET should 404
    auto res2 = cli.Get("/api/sessions/" + id);
    REQUIRE(res2 != nullptr);
    CHECK(res2->status == 404);
}

TEST_CASE("WebServer - DELETE /api/sessions/:id returns 404 for unknown id", "[web_server]") {
    ServerFixture f;
    auto cli = f.client();
    auto res = cli.Delete("/api/sessions/ghost");
    REQUIRE(res != nullptr);
    CHECK(res->status == 404);
}

// ---------------------------------------------------------------------------
// Agents
// ---------------------------------------------------------------------------

TEST_CASE("WebServer - GET /api/sessions/:id/agents returns agent list", "[web_server]") {
    ServerFixture f;
    const std::string id = f.create_session();

    auto cli = f.client();
    auto res = cli.Get("/api/sessions/" + id + "/agents");
    REQUIRE(res != nullptr);
    CHECK(res->status == 200);
    auto body = json::parse(res->body);
    REQUIRE(body.is_array());
    REQUIRE(body.size() == 1);
    CHECK(body[0]["name"] == "assistant");
    CHECK(body[0].contains("system_prompt"));
}

TEST_CASE("WebServer - PATCH /api/sessions/:id/agents/:name updates system_prompt",
          "[web_server]") {
    ServerFixture f;
    const std::string id = f.create_session();

    auto cli  = f.client();
    auto body = json{{"system_prompt", "You are grumpy."}}.dump();
    auto res  = cli.Patch("/api/sessions/" + id + "/agents/assistant",
                          body, "application/json");
    REQUIRE(res != nullptr);
    CHECK(res->status == 200);
    auto resp = json::parse(res->body);
    CHECK(resp["system_prompt"] == "You are grumpy.");

    // Verify the agents endpoint reflects the change
    auto res2 = cli.Get("/api/sessions/" + id + "/agents");
    REQUIRE(res2 != nullptr);
    auto agents = json::parse(res2->body);
    CHECK(agents[0]["system_prompt"] == "You are grumpy.");
}

TEST_CASE("WebServer - PATCH unknown agent returns 404", "[web_server]") {
    ServerFixture f;
    const std::string id = f.create_session();

    auto cli = f.client();
    auto res = cli.Patch("/api/sessions/" + id + "/agents/nobody",
                         json{{"system_prompt", "x"}}.dump(), "application/json");
    REQUIRE(res != nullptr);
    CHECK(res->status == 404);
}

TEST_CASE("WebServer - PATCH agent with invalid JSON returns 400", "[web_server]") {
    ServerFixture f;
    const std::string id = f.create_session();

    auto cli = f.client();
    auto res = cli.Patch("/api/sessions/" + id + "/agents/assistant",
                         "not-json", "application/json");
    REQUIRE(res != nullptr);
    CHECK(res->status == 400);
}

// ---------------------------------------------------------------------------
// Messages
// ---------------------------------------------------------------------------

TEST_CASE("WebServer - POST /api/sessions/:id/messages returns 202", "[web_server]") {
    ServerFixture f;
    const std::string id = f.create_session();

    auto cli  = f.client();
    auto body = json{{"content", "hello"}}.dump();
    auto res  = cli.Post("/api/sessions/" + id + "/messages",
                         body, "application/json");
    REQUIRE(res != nullptr);
    CHECK(res->status == 202);
}

TEST_CASE("WebServer - POST /api/sessions/:id/messages with missing content returns 400",
          "[web_server]") {
    ServerFixture f;
    const std::string id = f.create_session();

    auto cli = f.client();
    auto res = cli.Post("/api/sessions/" + id + "/messages",
                        json{{"other", "field"}}.dump(), "application/json");
    REQUIRE(res != nullptr);
    CHECK(res->status == 400);
}

TEST_CASE("WebServer - POST /api/sessions/:id/messages with invalid JSON returns 400",
          "[web_server]") {
    ServerFixture f;
    const std::string id = f.create_session();

    auto cli = f.client();
    auto res = cli.Post("/api/sessions/" + id + "/messages",
                        "bad json!!", "application/json");
    REQUIRE(res != nullptr);
    CHECK(res->status == 400);
}

// ---------------------------------------------------------------------------
// Shutdown
// ---------------------------------------------------------------------------

TEST_CASE("WebServer - POST /api/shutdown stops server", "[web_server]") {
    // Don't use the fixture here — we want to control the lifecycle manually
    WebServer server{make_test_config()};
    int port = server.bind_to_any_port("127.0.0.1");
    std::thread t([&] { server.listen_after_bind(); });
    while (!server.is_running())
        std::this_thread::sleep_for(std::chrono::milliseconds(5));

    httplib::Client cli("127.0.0.1", port);
    auto res = cli.Post("/api/shutdown");
    REQUIRE(res != nullptr);
    CHECK(res->status == 200);
    CHECK(json::parse(res->body)["ok"] == true);

    t.join(); // listen_after_bind() should have returned

    // Server is no longer running
    CHECK(!server.is_running());
}
