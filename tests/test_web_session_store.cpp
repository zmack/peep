/// @file test_web_session_store.cpp
/// @brief Unit tests for WebSessionStore lifecycle management.

#include "web/web_session_store.hpp"
#include "core/types.hpp"

#include <catch2/catch_test_macros.hpp>

using peep::AgentConfig;
using peep::AppConfig;
using peep::OrchestratorConfig;
using peep::web::WebSessionStore;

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

// ---------------------------------------------------------------------------
// Tests
// ---------------------------------------------------------------------------

TEST_CASE("WebSessionStore - starts empty", "[web_session_store]") {
    WebSessionStore store;
    CHECK(store.size() == 0);
}

TEST_CASE("WebSessionStore - create returns non-empty id", "[web_session_store]") {
    WebSessionStore store;
    const std::string id = store.create(make_test_config());
    CHECK(!id.empty());
}

TEST_CASE("WebSessionStore - get returns session after create", "[web_session_store]") {
    WebSessionStore store;
    const std::string id = store.create(make_test_config());
    auto ws = store.get(id);
    REQUIRE(ws != nullptr);
    CHECK(ws->id == id);
}

TEST_CASE("WebSessionStore - get returns nullptr for unknown id", "[web_session_store]") {
    WebSessionStore store;
    CHECK(store.get("no-such-id") == nullptr);
}

TEST_CASE("WebSessionStore - size increments on create", "[web_session_store]") {
    WebSessionStore store;
    const auto cfg = make_test_config();
    store.create(cfg);
    store.create(cfg);
    CHECK(store.size() == 2);
}

TEST_CASE("WebSessionStore - remove returns true for existing id", "[web_session_store]") {
    WebSessionStore store;
    const std::string id = store.create(make_test_config());
    CHECK(store.remove(id) == true);
}

TEST_CASE("WebSessionStore - remove returns false for unknown id", "[web_session_store]") {
    WebSessionStore store;
    CHECK(store.remove("ghost") == false);
}

TEST_CASE("WebSessionStore - get returns nullptr after remove", "[web_session_store]") {
    WebSessionStore store;
    const std::string id = store.create(make_test_config());
    store.remove(id);
    CHECK(store.get(id) == nullptr);
    CHECK(store.size() == 0);
}

TEST_CASE("WebSessionStore - create produces unique ids", "[web_session_store]") {
    WebSessionStore store;
    const auto cfg = make_test_config();
    const std::string id1 = store.create(cfg);
    const std::string id2 = store.create(cfg);
    const std::string id3 = store.create(cfg);
    CHECK(id1 != id2);
    CHECK(id2 != id3);
    CHECK(id1 != id3);
}

TEST_CASE("WebSessionStore - session config is a per-session copy", "[web_session_store]") {
    WebSessionStore store;
    auto cfg = make_test_config();
    const std::string id = store.create(cfg);

    // Mutate the original config — session's copy should be unaffected
    cfg.api_key = "changed";

    auto ws = store.get(id);
    REQUIRE(ws != nullptr);
    CHECK(ws->config.api_key == "test-key");
}

TEST_CASE("WebSessionStore - session has observer", "[web_session_store]") {
    WebSessionStore store;
    const std::string id = store.create(make_test_config());
    auto ws = store.get(id);
    REQUIRE(ws != nullptr);
    CHECK(ws->observer != nullptr);
}

TEST_CASE("WebSessionStore - session is not in-progress initially", "[web_session_store]") {
    WebSessionStore store;
    const std::string id = store.create(make_test_config());
    auto ws = store.get(id);
    REQUIRE(ws != nullptr);
    std::lock_guard lock(ws->turn_mutex);
    CHECK(ws->turn_in_progress == false);
}

TEST_CASE("WebSessionStore - session agents match config", "[web_session_store]") {
    WebSessionStore store;
    const std::string id = store.create(make_test_config());
    auto ws = store.get(id);
    REQUIRE(ws != nullptr);
    REQUIRE(ws->config.agents.size() == 1);
    CHECK(ws->config.agents[0].name == "assistant");
}
