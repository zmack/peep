/// @file test_session.cpp
/// @brief Unit tests for the Session class (persistence and metadata).

#include "session/session.hpp"
#include "core/types.hpp"

#include "helpers/temp_file.hpp"

#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <stdexcept>
#include <string>

using peep::Message;
using peep::Session;
using peep::test::TempFile;

static Message make_msg(const std::string& role,
                         const std::string& content,
                         const std::string& agent = "") {
    Message m;
    m.role       = role;
    m.content    = content;
    m.agent_name = agent;
    return m;
}

TEST_CASE("Session - default constructor gives non-empty id", "[session]") {
    Session s;
    CHECK(!s.id().empty());
}

TEST_CASE("Session - config_path constructor gives non-empty id", "[session]") {
    Session s{"config.toml"};
    CHECK(!s.id().empty());
}

TEST_CASE("Session - two sessions have distinct ids", "[session]") {
    Session a, b;
    CHECK(a.id() != b.id());
}

TEST_CASE("Session - created_at is non-empty", "[session]") {
    Session s;
    CHECK(!s.created_at().empty());
}

TEST_CASE("Session - add_message visible in conversation", "[session]") {
    Session s;
    s.add_message(make_msg("user", "hello"));
    auto hist = s.conversation().get_history();
    REQUIRE(hist.size() == 1);
    CHECK(hist[0].content == "hello");
}

TEST_CASE("Session - save and load round-trips messages", "[session]") {
    TempFile f;
    Session s{"cfg.toml"};
    s.add_message(make_msg("user",      "question", "user"));
    s.add_message(make_msg("assistant", "answer",   "bot"));
    s.save(f.path());

    Session s2 = Session::load(f.path());
    CHECK(s2.id() == s.id());

    auto hist = s2.conversation().get_history();
    REQUIRE(hist.size() == 2);
    CHECK(hist[0].role    == "user");
    CHECK(hist[0].content == "question");
    CHECK(hist[1].role    == "assistant");
    CHECK(hist[1].content == "answer");
}

TEST_CASE("Session - load non-existent file throws", "[session]") {
    CHECK_THROWS_AS(Session::load("/tmp/peep_no_such_file_xyz.json"),
                    std::exception);
}

TEST_CASE("Session - load invalid JSON throws", "[session]") {
    TempFile f{"not json at all"};
    CHECK_THROWS_AS(Session::load(f.path()), std::exception);
}

TEST_CASE("Session - conversation() reference allows mutation", "[session]") {
    Session s;
    s.conversation().clear(); // should not throw
    CHECK(s.conversation().size() == 0);
}

TEST_CASE("Session - move constructor preserves id and messages", "[session]") {
    Session s1{"cfg.toml"};
    s1.add_message(make_msg("user", "hi"));
    std::string id1 = s1.id();

    Session s2{std::move(s1)};
    CHECK(s2.id() == id1);
    CHECK(s2.conversation().size() == 1);
}

TEST_CASE("Session - move assignment preserves id and messages", "[session]") {
    Session s1;
    s1.add_message(make_msg("user", "hi"));
    std::string id1 = s1.id();

    Session s2;
    s2 = std::move(s1);
    CHECK(s2.id() == id1);
    CHECK(s2.conversation().size() == 1);
}
