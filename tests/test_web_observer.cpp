/// @file test_web_observer.cpp
/// @brief Unit tests for WebObserver — event buffering and delivery.

#include "web/web_observer.hpp"

#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include <chrono>
#include <thread>

using peep::UsageStats;
using peep::web::WebObserver;
using json = nlohmann::json;

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

static std::string first_event_of(WebObserver& obs, const std::string& event_name) {
    auto events = obs.wait_for_events(0);
    for (const auto& ev : events)
        if (ev.event == event_name) return ev.data;
    return "";
}

// ---------------------------------------------------------------------------
// Basic buffering
// ---------------------------------------------------------------------------

TEST_CASE("WebObserver - on_orchestrator_deciding pushes event", "[web_observer]") {
    WebObserver obs;
    obs.on_orchestrator_deciding();
    auto events = obs.wait_for_events(0);
    REQUIRE(events.size() == 1);
    CHECK(events[0].event == "orchestrator_deciding");
    CHECK(events[0].seq   == 1);
    CHECK(json::parse(events[0].data) == json::object());
}

TEST_CASE("WebObserver - on_orchestrator_decision carries agent_name", "[web_observer]") {
    WebObserver obs;
    obs.on_orchestrator_decision("bob");
    auto data = json::parse(first_event_of(obs, "orchestrator_decision"));
    CHECK(data["agent_name"] == "bob");
}

TEST_CASE("WebObserver - on_agent_started carries agent_name", "[web_observer]") {
    WebObserver obs;
    obs.on_agent_started("alice");
    auto data = json::parse(first_event_of(obs, "agent_started"));
    CHECK(data["agent_name"] == "alice");
}

TEST_CASE("WebObserver - on_token carries agent_name and token", "[web_observer]") {
    WebObserver obs;
    obs.on_token("alice", "hello");
    auto data = json::parse(first_event_of(obs, "token"));
    CHECK(data["agent_name"] == "alice");
    CHECK(data["token"] == "hello");
}

TEST_CASE("WebObserver - on_agent_finished carries full_response", "[web_observer]") {
    WebObserver obs;
    obs.on_agent_finished("alice", "the whole reply");
    auto data = json::parse(first_event_of(obs, "agent_finished"));
    CHECK(data["agent_name"] == "alice");
    CHECK(data["full_response"] == "the whole reply");
}

TEST_CASE("WebObserver - on_tool_executing carries tool_name and arguments", "[web_observer]") {
    WebObserver obs;
    obs.on_tool_executing("shell", R"({"cmd":"ls"})");
    auto data = json::parse(first_event_of(obs, "tool_executing"));
    CHECK(data["tool_name"] == "shell");
    CHECK(data["arguments"] == R"({"cmd":"ls"})");
}

TEST_CASE("WebObserver - on_tool_result carries result", "[web_observer]") {
    WebObserver obs;
    obs.on_tool_result("file1.txt\nfile2.txt");
    auto data = json::parse(first_event_of(obs, "tool_result"));
    CHECK(data["result"] == "file1.txt\nfile2.txt");
}

TEST_CASE("WebObserver - on_usage carries token counts and cost", "[web_observer]") {
    WebObserver obs;
    UsageStats u;
    u.prompt_tokens     = 100;
    u.completion_tokens = 50;
    u.cost              = 0.0042;
    obs.on_usage("alice", u);
    auto data = json::parse(first_event_of(obs, "usage"));
    CHECK(data["agent_name"]        == "alice");
    CHECK(data["prompt_tokens"]     == 100);
    CHECK(data["completion_tokens"] == 50);
}

TEST_CASE("WebObserver - on_yield_to_user pushes event", "[web_observer]") {
    WebObserver obs;
    obs.on_yield_to_user();
    auto events = obs.wait_for_events(0);
    REQUIRE(events.size() == 1);
    CHECK(events[0].event == "yield_to_user");
}

TEST_CASE("WebObserver - on_error carries message", "[web_observer]") {
    WebObserver obs;
    obs.on_error("something went wrong");
    auto data = json::parse(first_event_of(obs, "error"));
    CHECK(data["message"] == "something went wrong");
}

// ---------------------------------------------------------------------------
// Sequence numbers
// ---------------------------------------------------------------------------

TEST_CASE("WebObserver - sequence numbers increment", "[web_observer]") {
    WebObserver obs;
    obs.on_orchestrator_deciding();
    obs.on_agent_started("a");
    obs.on_token("a", "hi");
    auto events = obs.wait_for_events(0);
    REQUIRE(events.size() == 3);
    CHECK(events[0].seq == 1);
    CHECK(events[1].seq == 2);
    CHECK(events[2].seq == 3);
}

TEST_CASE("WebObserver - wait_for_events filters by last_seq", "[web_observer]") {
    WebObserver obs;
    obs.on_orchestrator_deciding();  // seq 1
    obs.on_agent_started("a");       // seq 2
    obs.on_token("a", "hi");         // seq 3

    auto events = obs.wait_for_events(2);
    REQUIRE(events.size() == 1);
    CHECK(events[0].seq   == 3);
    CHECK(events[0].event == "token");
}

TEST_CASE("WebObserver - wait_for_events blocks until new event arrives", "[web_observer]") {
    WebObserver obs;

    // Push one event so wait_for_events(0) returns it immediately
    obs.on_orchestrator_deciding(); // seq 1

    // Now block on seq 1 from another thread and push seq 2 after a delay
    std::thread pusher([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
        obs.on_agent_started("bob");
    });

    auto events = obs.wait_for_events(1);
    pusher.join();

    REQUIRE(events.size() == 1);
    CHECK(events[0].event == "agent_started");
}

// ---------------------------------------------------------------------------
// close()
// ---------------------------------------------------------------------------

TEST_CASE("WebObserver - close() unblocks wait_for_events", "[web_observer]") {
    WebObserver obs;
    obs.on_orchestrator_deciding(); // seq 1

    std::thread closer([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
        obs.close();
    });

    // Waiting past all existing events; should unblock when closed
    auto events = obs.wait_for_events(1);
    closer.join();
    CHECK(events.empty());
}

TEST_CASE("WebObserver - events not pushed after close", "[web_observer]") {
    WebObserver obs;
    obs.close();
    obs.on_orchestrator_deciding();
    // Since closed, push_event is a no-op; wait_for_events with last_seq=0
    // returns immediately with empty (closed flag set)
    auto events = obs.wait_for_events(0);
    CHECK(events.empty());
}

// ---------------------------------------------------------------------------
// Tool confirm
// ---------------------------------------------------------------------------

TEST_CASE("WebObserver - on_tool_confirm pushes SSE event and resolves via separate thread",
          "[web_observer]") {
    WebObserver obs;

    std::thread resolver([&] {
        // Wait until the tool_confirm SSE event is in the buffer, then resolve
        auto events = obs.wait_for_events(0);
        REQUIRE(!events.empty());
        CHECK(events[0].event == "tool_confirm");
        obs.resolve_tool_confirm("shell", true);
    });

    bool allowed = obs.on_tool_confirm("shell", R"({"cmd":"ls"})");
    resolver.join();

    CHECK(allowed == true);
}

TEST_CASE("WebObserver - resolve_tool_confirm with allow=false", "[web_observer]") {
    WebObserver obs;

    std::thread resolver([&] {
        obs.wait_for_events(0); // wait until the event is buffered
        obs.resolve_tool_confirm("shell", false);
    });

    bool allowed = obs.on_tool_confirm("shell", "{}");
    resolver.join();

    CHECK(allowed == false);
}
