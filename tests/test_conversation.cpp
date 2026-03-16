/// @file test_conversation.cpp
/// @brief Unit tests for the Conversation class.

#include "agent/conversation.hpp"
#include "core/types.hpp"

#include <catch2/catch_test_macros.hpp>
#include <string>
#include <vector>

using peep::AgentConfig;
using peep::Conversation;
using peep::Message;

static Message make_message(const std::string& role,
                             const std::string& content,
                             const std::string& agent_name = "") {
    Message m;
    m.role       = role;
    m.content    = content;
    m.agent_name = agent_name;
    return m;
}

static AgentConfig make_agent(const std::string& name,
                               const std::string& description = "",
                               const std::string& system_prompt = "") {
    AgentConfig a;
    a.name          = name;
    a.description   = description;
    a.system_prompt = system_prompt;
    return a;
}

TEST_CASE("Conversation - starts empty", "[conversation]") {
    Conversation c;
    CHECK(c.size() == 0);
    CHECK(c.get_history().empty());
}

TEST_CASE("Conversation - add and retrieve messages", "[conversation]") {
    Conversation c;
    c.add_message(make_message("user", "hello", "user"));
    c.add_message(make_message("assistant", "hi", "agent1"));

    auto hist = c.get_history();
    REQUIRE(hist.size() == 2);
    CHECK(hist[0].role    == "user");
    CHECK(hist[0].content == "hello");
    CHECK(hist[1].role    == "assistant");
    CHECK(hist[1].content == "hi");
}

TEST_CASE("Conversation - clear removes all messages", "[conversation]") {
    Conversation c;
    c.add_message(make_message("user", "msg"));
    REQUIRE(c.size() == 1);
    c.clear();
    CHECK(c.size() == 0);
}

TEST_CASE("Conversation - timestamp set automatically", "[conversation]") {
    Conversation c;
    c.add_message(make_message("user", "hi"));
    auto hist = c.get_history();
    REQUIRE(!hist.empty());
    CHECK(!hist[0].timestamp.empty());
}

TEST_CASE("Conversation - explicit timestamp preserved", "[conversation]") {
    Conversation c;
    Message m = make_message("user", "hi");
    m.timestamp = "2024-01-01T00:00:00Z";
    c.add_message(m);
    CHECK(c.get_history()[0].timestamp == "2024-01-01T00:00:00Z");
}

TEST_CASE("Conversation - get_history_for_agent prepends system message", "[conversation]") {
    Conversation c;
    auto agent = make_agent("writer", "writes prose", "You are a writer.");
    std::vector<AgentConfig> all_agents = {agent};

    auto hist = c.get_history_for_agent(agent, all_agents);
    REQUIRE(hist.size() == 1);
    CHECK(hist[0].role == "system");
    CHECK(hist[0].content.find("You are a writer.") != std::string::npos);
}

TEST_CASE("Conversation - get_history_for_agent lists other agents in system message", "[conversation]") {
    Conversation c;
    auto writer  = make_agent("writer",     "writes text",    "Be a writer.");
    auto analyst = make_agent("analyst",    "analyses data",  "Be an analyst.");
    std::vector<AgentConfig> all_agents = {writer, analyst};

    auto hist = c.get_history_for_agent(writer, all_agents);
    REQUIRE(!hist.empty());
    CHECK(hist[0].role == "system");
    // analyst should be mentioned
    CHECK(hist[0].content.find("analyst") != std::string::npos);
    // writer itself should NOT appear as 'other participant'
    CHECK(hist[0].content.find("writes text") == std::string::npos);
}

TEST_CASE("Conversation - own assistant messages kept as assistant", "[conversation]") {
    Conversation c;
    c.add_message(make_message("assistant", "my reply", "writer"));

    auto writer = make_agent("writer", "writes");
    std::vector<AgentConfig> all_agents = {writer};
    auto hist = c.get_history_for_agent(writer, all_agents);

    // system + the message
    REQUIRE(hist.size() == 2);
    CHECK(hist[1].role    == "assistant");
    CHECK(hist[1].content == "my reply");
}

TEST_CASE("Conversation - other agent's messages remapped to user role", "[conversation]") {
    Conversation c;
    c.add_message(make_message("assistant", "analyst says this", "analyst"));

    auto writer  = make_agent("writer",  "writes");
    auto analyst = make_agent("analyst", "analyses");
    std::vector<AgentConfig> all_agents = {writer, analyst};
    auto hist = c.get_history_for_agent(writer, all_agents);

    REQUIRE(hist.size() == 2);
    CHECK(hist[1].role == "user");
    CHECK(hist[1].content == "[analyst]: analyst says this");
}

TEST_CASE("Conversation - user messages passed through unchanged", "[conversation]") {
    Conversation c;
    c.add_message(make_message("user", "please help", "user"));

    auto writer = make_agent("writer", "writes");
    std::vector<AgentConfig> all_agents = {writer};
    auto hist = c.get_history_for_agent(writer, all_agents);

    REQUIRE(hist.size() == 2);
    CHECK(hist[1].role    == "user");
    CHECK(hist[1].content == "please help");
}

TEST_CASE("Conversation - JSON round-trip preserves messages", "[conversation]") {
    Conversation c;
    c.add_message(make_message("user",      "question", "user"));
    c.add_message(make_message("assistant", "answer",   "bot"));

    auto j  = c.to_json();
    auto c2 = Conversation::from_json(j);

    auto h1 = c.get_history();
    auto h2 = c2.get_history();
    REQUIRE(h1.size() == h2.size());
    for (std::size_t i = 0; i < h1.size(); ++i) {
        CHECK(h1[i].role       == h2[i].role);
        CHECK(h1[i].content    == h2[i].content);
        CHECK(h1[i].agent_name == h2[i].agent_name);
    }
}

TEST_CASE("Conversation - move constructor transfers messages", "[conversation]") {
    Conversation c1;
    c1.add_message(make_message("user", "hi"));
    Conversation c2{std::move(c1)};
    CHECK(c2.size() == 1);
}

TEST_CASE("Conversation - move assignment transfers messages", "[conversation]") {
    Conversation c1;
    c1.add_message(make_message("user", "hi"));
    Conversation c2;
    c2 = std::move(c1);
    CHECK(c2.size() == 1);
}
