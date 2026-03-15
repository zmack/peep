/// @file test_tool_calls.cpp
/// @brief Tests for the tool-call execution pipeline and tool message handling.
///
/// Covers:
///   - execute_tool_calls(): normal execution, confirm/deny, unknown tool, error
///   - Conversation: role:"tool" messages in get_history_for_agent and JSON round-trip
///   - Session: tool_call_id and tool_calls fields persisted across save/load

#include "tools/tool_executor.hpp"
#include "agent/conversation.hpp"
#include "core/types.hpp"
#include "session/session.hpp"
#include "tools/tool_registry.hpp"

#include "helpers/temp_file.hpp"

#include <catch2/catch_test_macros.hpp>
#include <optional>
#include <string>
#include <vector>

using peep::Conversation;
using peep::IConversationObserver;
using peep::Message;
using peep::Session;
using peep::ToolCall;
using peep::ToolConfig;
using peep::ToolRegistry;
using peep::UsageStats;
using peep::execute_tool_calls;
using peep::test::TempFile;

// ---------------------------------------------------------------------------
// Test observer — records every call for assertions
// ---------------------------------------------------------------------------

struct RecordingObserver : IConversationObserver {
    std::vector<std::string> executing;   // tool names passed to on_tool_executing
    std::vector<std::string> results;     // results passed to on_tool_result
    std::vector<std::string> confirmed;   // tools for which on_tool_confirm was called
    bool confirm_answer{true};            // what on_tool_confirm returns

    void on_orchestrator_deciding() override {}
    void on_orchestrator_decision(const std::string&) override {}
    void on_agent_started(const std::string&) override {}
    void on_token(const std::string&, const std::string&) override {}
    void on_agent_finished(const std::string&, const std::string&) override {}
    void on_tool_executing(const std::string& name, const std::string&) override {
        executing.push_back(name);
    }
    void on_tool_result(const std::string& r) override {
        results.push_back(r);
    }
    bool on_tool_confirm(const std::string& name, const std::string&) override {
        confirmed.push_back(name);
        return confirm_answer;
    }
    void on_usage(const std::string&, const UsageStats&) override {}
    void on_yield_to_user() override {}
    void on_error(const std::string&) override {}
};

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

static ToolConfig make_tool(const std::string& name,
                             const std::string& command,
                             bool confirm = false) {
    ToolConfig t;
    t.name                  = name;
    t.description           = "test";
    t.command               = command;
    t.timeout_seconds       = 5;
    t.confirm_before_execute = confirm;
    return t;
}

static ToolCall make_call(const std::string& id,
                           const std::string& name,
                           const std::string& args = "{}") {
    ToolCall tc;
    tc.id            = id;
    tc.function_name = name;
    tc.arguments     = args;
    return tc;
}

// ===========================================================================
// execute_tool_calls — core flow
// ===========================================================================

TEST_CASE("execute_tool_calls - runs tool and injects result into session", "[tool_calls]") {
    Session          session;
    ToolRegistry     tools;
    RecordingObserver obs;

    tools.register_tool(make_tool("greet", "echo hello"));

    execute_tool_calls("agent1", {make_call("id1", "greet")}, tools, session, obs);

    // observer notified
    REQUIRE(obs.executing.size() == 1);
    CHECK(obs.executing[0] == "greet");
    REQUIRE(obs.results.size() == 1);
    CHECK(obs.results[0].find("hello") != std::string::npos);

    // result injected into session
    auto hist = session.conversation().get_history();
    REQUIRE(hist.size() == 1);
    CHECK(hist[0].role == "tool");
    CHECK(hist[0].content.find("hello") != std::string::npos);
    REQUIRE(hist[0].tool_call_id.has_value());
    CHECK(hist[0].tool_call_id.value() == "id1");
    CHECK(hist[0].agent_name == "agent1");
}

TEST_CASE("execute_tool_calls - multiple calls all executed in order", "[tool_calls]") {
    Session          session;
    ToolRegistry     tools;
    RecordingObserver obs;

    tools.register_tool(make_tool("a", "echo alpha"));
    tools.register_tool(make_tool("b", "echo beta"));

    execute_tool_calls("bot", {make_call("1", "a"), make_call("2", "b")}, tools, session, obs);

    CHECK(obs.executing.size() == 2);
    auto hist = session.conversation().get_history();
    REQUIRE(hist.size() == 2);
    CHECK(hist[0].tool_call_id.value() == "1");
    CHECK(hist[1].tool_call_id.value() == "2");
}

TEST_CASE("execute_tool_calls - unknown tool injects error message", "[tool_calls]") {
    Session          session;
    ToolRegistry     tools;   // empty
    RecordingObserver obs;

    execute_tool_calls("bot", {make_call("x", "missing")}, tools, session, obs);

    // on_tool_executing IS still called (no guard before execute)
    REQUIRE(obs.results.size() == 1);
    CHECK(obs.results[0].find("Tool error") != std::string::npos);

    auto hist = session.conversation().get_history();
    REQUIRE(hist.size() == 1);
    CHECK(hist[0].role == "tool");
    CHECK(hist[0].content.find("Tool error") != std::string::npos);
}

TEST_CASE("execute_tool_calls - confirm=true, user approves: tool runs", "[tool_calls]") {
    Session          session;
    ToolRegistry     tools;
    RecordingObserver obs;
    obs.confirm_answer = true;

    tools.register_tool(make_tool("risky", "echo ran", /*confirm=*/true));
    execute_tool_calls("bot", {make_call("c1", "risky")}, tools, session, obs);

    REQUIRE(obs.confirmed.size() == 1);
    CHECK(obs.confirmed[0] == "risky");
    REQUIRE(obs.executing.size() == 1);

    auto hist = session.conversation().get_history();
    REQUIRE(hist.size() == 1);
    CHECK(hist[0].content.find("ran") != std::string::npos);
}

TEST_CASE("execute_tool_calls - confirm=true, user denies: skip message injected", "[tool_calls]") {
    Session          session;
    ToolRegistry     tools;
    RecordingObserver obs;
    obs.confirm_answer = false;

    tools.register_tool(make_tool("risky", "echo ran", /*confirm=*/true));
    execute_tool_calls("bot", {make_call("c2", "risky")}, tools, session, obs);

    REQUIRE(obs.confirmed.size() == 1);
    CHECK(obs.executing.empty()); // must NOT have executed

    auto hist = session.conversation().get_history();
    REQUIRE(hist.size() == 1);
    CHECK(hist[0].role == "tool");
    CHECK(hist[0].content.find("declined") != std::string::npos);
    CHECK(hist[0].tool_call_id.value() == "c2");
}

TEST_CASE("execute_tool_calls - confirm=false skips confirmation prompt entirely", "[tool_calls]") {
    Session          session;
    ToolRegistry     tools;
    RecordingObserver obs;

    tools.register_tool(make_tool("safe", "echo ok", /*confirm=*/false));
    execute_tool_calls("bot", {make_call("s1", "safe")}, tools, session, obs);

    CHECK(obs.confirmed.empty()); // on_tool_confirm must NOT be called
    CHECK(obs.executing.size() == 1);
}

TEST_CASE("execute_tool_calls - mixed confirm/no-confirm in one batch", "[tool_calls]") {
    Session          session;
    ToolRegistry     tools;
    RecordingObserver obs;
    obs.confirm_answer = false; // deny all confirms

    tools.register_tool(make_tool("safe",  "echo safe",  /*confirm=*/false));
    tools.register_tool(make_tool("risky", "echo risky", /*confirm=*/true));

    execute_tool_calls("bot",
        {make_call("1", "safe"), make_call("2", "risky")},
        tools, session, obs);

    CHECK(obs.confirmed.size() == 1);  // only risky prompted
    CHECK(obs.executing.size() == 1);  // only safe ran

    auto hist = session.conversation().get_history();
    REQUIRE(hist.size() == 2);
    CHECK(hist[0].content.find("safe") != std::string::npos);
    CHECK(hist[1].content.find("declined") != std::string::npos);
}

TEST_CASE("execute_tool_calls - empty call list is a no-op", "[tool_calls]") {
    Session          session;
    ToolRegistry     tools;
    RecordingObserver obs;

    execute_tool_calls("bot", {}, tools, session, obs);

    CHECK(obs.executing.empty());
    CHECK(session.conversation().size() == 0);
}

// ===========================================================================
// Conversation — tool message history
// ===========================================================================

TEST_CASE("Conversation - tool messages pass through get_history_for_agent unchanged", "[tool_calls]") {
    Conversation conv;

    Message tool_msg;
    tool_msg.role         = "tool";
    tool_msg.content      = "result data";
    tool_msg.agent_name   = "bot";
    tool_msg.tool_call_id = "tc42";
    conv.add_message(tool_msg);

    peep::AgentConfig agent;
    agent.name = "bot";
    std::vector<peep::AgentConfig> all = {agent};

    auto hist = conv.get_history_for_agent(agent, all);
    // system msg + the tool msg
    REQUIRE(hist.size() == 2);
    CHECK(hist[1].role == "tool");
    CHECK(hist[1].content == "result data");
    REQUIRE(hist[1].tool_call_id.has_value());
    CHECK(hist[1].tool_call_id.value() == "tc42");
}

TEST_CASE("Conversation - tool_calls field round-trips through JSON", "[tool_calls]") {
    Conversation conv;

    Message asst;
    asst.role       = "assistant";
    asst.content    = "";
    asst.agent_name = "bot";
    ToolCall tc;
    tc.id            = "call_abc";
    tc.function_name = "shell";
    tc.arguments     = R"({"cmd":"ls"})";
    asst.tool_calls  = {tc};
    conv.add_message(asst);

    auto conv2 = Conversation::from_json(conv.to_json());
    auto hist  = conv2.get_history();
    REQUIRE(hist.size() == 1);
    REQUIRE(hist[0].tool_calls.has_value());
    REQUIRE(hist[0].tool_calls->size() == 1);
    CHECK(hist[0].tool_calls->at(0).id            == "call_abc");
    CHECK(hist[0].tool_calls->at(0).function_name == "shell");
    CHECK(hist[0].tool_calls->at(0).arguments     == R"({"cmd":"ls"})");
}

TEST_CASE("Conversation - tool_call_id round-trips through JSON", "[tool_calls]") {
    Conversation conv;

    Message tool_msg;
    tool_msg.role         = "tool";
    tool_msg.content      = "output";
    tool_msg.tool_call_id = "id_xyz";
    conv.add_message(tool_msg);

    auto conv2 = Conversation::from_json(conv.to_json());
    auto hist  = conv2.get_history();
    REQUIRE(hist.size() == 1);
    REQUIRE(hist[0].tool_call_id.has_value());
    CHECK(hist[0].tool_call_id.value() == "id_xyz");
}

// ===========================================================================
// Session — tool fields persist across save/load
// ===========================================================================

TEST_CASE("Session - tool_calls and tool_call_id survive save/load", "[tool_calls]") {
    TempFile f;
    Session  session;

    // assistant message with tool_calls
    Message asst;
    asst.role       = "assistant";
    asst.content    = "";
    asst.agent_name = "bot";
    ToolCall tc;
    tc.id = "c1"; tc.function_name = "echo"; tc.arguments = "{}";
    asst.tool_calls = {tc};
    session.add_message(asst);

    // tool result message
    Message result;
    result.role         = "tool";
    result.content      = "hello";
    result.agent_name   = "bot";
    result.tool_call_id = "c1";
    session.add_message(result);

    session.save(f.path());
    Session loaded = Session::load(f.path());
    auto hist = loaded.conversation().get_history();

    REQUIRE(hist.size() == 2);
    REQUIRE(hist[0].tool_calls.has_value());
    CHECK(hist[0].tool_calls->at(0).id == "c1");
    REQUIRE(hist[1].tool_call_id.has_value());
    CHECK(hist[1].tool_call_id.value() == "c1");
    CHECK(hist[1].content == "hello");
}
