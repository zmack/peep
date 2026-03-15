/// @file test_tool_registry.cpp
/// @brief Unit tests for ToolRegistry registration and execution.

#include "tools/tool_registry.hpp"
#include "core/types.hpp"

#include <catch2/catch_test_macros.hpp>
#include <stdexcept>
#include <string>

using peep::ToolConfig;
using peep::ToolRegistry;

static ToolConfig make_tool(const std::string& name,
                             const std::string& command,
                             int timeout = 5) {
    ToolConfig t;
    t.name            = name;
    t.description     = "test tool";
    t.command         = command;
    t.timeout_seconds = timeout;
    return t;
}

// ---------------------------------------------------------------------------
// Registration
// ---------------------------------------------------------------------------

TEST_CASE("ToolRegistry - starts empty", "[tool_registry]") {
    ToolRegistry r;
    CHECK(r.all_tools().empty());
    CHECK(!r.find_tool("anything").has_value());
}

TEST_CASE("ToolRegistry - register and find tool", "[tool_registry]") {
    ToolRegistry r;
    r.register_tool(make_tool("echo", "echo hi"));
    auto opt = r.find_tool("echo");
    REQUIRE(opt.has_value());
    CHECK(opt->name == "echo");
    CHECK(opt->command == "echo hi");
}

TEST_CASE("ToolRegistry - registering same name replaces existing", "[tool_registry]") {
    ToolRegistry r;
    r.register_tool(make_tool("t", "echo first"));
    r.register_tool(make_tool("t", "echo second"));
    auto opt = r.find_tool("t");
    REQUIRE(opt.has_value());
    CHECK(opt->command == "echo second");
    CHECK(r.all_tools().size() == 1);
}

TEST_CASE("ToolRegistry - load_from_config registers multiple tools", "[tool_registry]") {
    ToolRegistry r;
    std::vector<ToolConfig> cfg = {
        make_tool("a", "echo a"),
        make_tool("b", "echo b"),
        make_tool("c", "echo c"),
    };
    r.load_from_config(cfg);
    CHECK(r.all_tools().size() == 3);
    CHECK(r.find_tool("a").has_value());
    CHECK(r.find_tool("b").has_value());
    CHECK(r.find_tool("c").has_value());
}

// ---------------------------------------------------------------------------
// Execution
// ---------------------------------------------------------------------------

TEST_CASE("ToolRegistry - execute unknown tool throws via future", "[tool_registry]") {
    ToolRegistry r;
    auto f = r.execute_tool("nonexistent", "{}");
    CHECK_THROWS_AS(f.get(), std::exception);
}

TEST_CASE("ToolRegistry - execute simple echo command", "[tool_registry]") {
    ToolRegistry r;
    r.register_tool(make_tool("greet", "echo hello"));
    auto f = r.execute_tool("greet", "{}");
    std::string out = f.get();
    CHECK(out.find("hello") != std::string::npos);
}

TEST_CASE("ToolRegistry - tool argument injected as env var", "[tool_registry]") {
    ToolRegistry r;
    // Use a sub-shell so TOOL_ARG_msg is expanded inside the child env,
    // not by the outer shell before the inline assignment takes effect.
    ToolConfig t = make_tool("printer", "sh -c 'echo $TOOL_ARG_msg'");
    t.parameters_schema = R"({"type":"object","properties":{"msg":{"type":"string"}}})";
    r.register_tool(t);

    auto f = r.execute_tool("printer", R"({"msg":"world"})");
    std::string out = f.get();
    CHECK(out.find("world") != std::string::npos);
}

TEST_CASE("ToolRegistry - non-zero exit code appended to output", "[tool_registry]") {
    ToolRegistry r;
    r.register_tool(make_tool("fail", "sh -c 'echo oops; exit 42'"));
    auto f   = r.execute_tool("fail", "{}");
    std::string out = f.get();
    CHECK(out.find("oops") != std::string::npos);
    CHECK(out.find("exit code") != std::string::npos);
}

