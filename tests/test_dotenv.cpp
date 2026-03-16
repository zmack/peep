/// @file test_dotenv.cpp
/// @brief Unit tests for the dotenv loader.

#include "config/dotenv.hpp"

#include "helpers/env_guard.hpp"
#include "helpers/temp_file.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <string>

using peep::load_dotenv;
using peep::test::EnvGuard;
using peep::test::TempFile;

TEST_CASE("dotenv - plain KEY=value", "[dotenv]") {
    EnvGuard g{"PEEP_TEST_VAR"};
    g.unset();
    TempFile f{"PEEP_TEST_VAR=hello\n"};
    load_dotenv(f.path());
    const char* v = ::getenv("PEEP_TEST_VAR");
    REQUIRE(v != nullptr);
    CHECK(std::string{v} == "hello");
}

TEST_CASE("dotenv - double-quoted value strips quotes", "[dotenv]") {
    EnvGuard g{"PEEP_TEST_DQ"};
    g.unset();
    TempFile f{"PEEP_TEST_DQ=\"quoted value\"\n"};
    load_dotenv(f.path());
    const char* v = ::getenv("PEEP_TEST_DQ");
    REQUIRE(v != nullptr);
    CHECK(std::string{v} == "quoted value");
}

TEST_CASE("dotenv - single-quoted value strips quotes", "[dotenv]") {
    EnvGuard g{"PEEP_TEST_SQ"};
    g.unset();
    TempFile f{"PEEP_TEST_SQ='single quoted'\n"};
    load_dotenv(f.path());
    const char* v = ::getenv("PEEP_TEST_SQ");
    REQUIRE(v != nullptr);
    CHECK(std::string{v} == "single quoted");
}

TEST_CASE("dotenv - comment lines are ignored", "[dotenv]") {
    EnvGuard g{"PEEP_TEST_COMMENT"};
    g.unset();
    TempFile f{"# this is a comment\nPEEP_TEST_COMMENT=set\n"};
    load_dotenv(f.path());
    const char* v = ::getenv("PEEP_TEST_COMMENT");
    REQUIRE(v != nullptr);
    CHECK(std::string{v} == "set");
}

TEST_CASE("dotenv - blank lines are ignored", "[dotenv]") {
    EnvGuard g{"PEEP_TEST_BLANK"};
    g.unset();
    TempFile f{"\n\nPEEP_TEST_BLANK=yes\n\n"};
    load_dotenv(f.path());
    const char* v = ::getenv("PEEP_TEST_BLANK");
    REQUIRE(v != nullptr);
    CHECK(std::string{v} == "yes");
}

TEST_CASE("dotenv - existing env var is not overwritten", "[dotenv]") {
    EnvGuard g{"PEEP_TEST_EXISTING"};
    g.set("original");
    TempFile f{"PEEP_TEST_EXISTING=replaced\n"};
    load_dotenv(f.path());
    const char* v = ::getenv("PEEP_TEST_EXISTING");
    REQUIRE(v != nullptr);
    CHECK(std::string{v} == "original"); // must not be overwritten
}

TEST_CASE("dotenv - inline comment stripped from unquoted value", "[dotenv]") {
    EnvGuard g{"PEEP_TEST_INLINE"};
    g.unset();
    TempFile f{"PEEP_TEST_INLINE=value #comment\n"};
    load_dotenv(f.path());
    const char* v = ::getenv("PEEP_TEST_INLINE");
    REQUIRE(v != nullptr);
    CHECK(std::string{v} == "value");
}

TEST_CASE("dotenv - missing file does nothing (no throw)", "[dotenv]") {
    CHECK_NOTHROW(load_dotenv("/tmp/peep_no_such_dotenv_xyz.env"));
}

TEST_CASE("dotenv - multiple variables loaded in one file", "[dotenv]") {
    EnvGuard ga{"PEEP_TEST_A"};
    EnvGuard gb{"PEEP_TEST_B"};
    ga.unset();
    gb.unset();
    TempFile f{"PEEP_TEST_A=alpha\nPEEP_TEST_B=beta\n"};
    load_dotenv(f.path());
    REQUIRE(::getenv("PEEP_TEST_A") != nullptr);
    REQUIRE(::getenv("PEEP_TEST_B") != nullptr);
    CHECK(std::string{::getenv("PEEP_TEST_A")} == "alpha");
    CHECK(std::string{::getenv("PEEP_TEST_B")} == "beta");
}

TEST_CASE("dotenv - leading whitespace before key is stripped", "[dotenv]") {
    EnvGuard g{"PEEP_TEST_LEAD"};
    g.unset();
    TempFile f{"  PEEP_TEST_LEAD=trimmed\n"};
    load_dotenv(f.path());
    const char* v = ::getenv("PEEP_TEST_LEAD");
    REQUIRE(v != nullptr);
    CHECK(std::string{v} == "trimmed");
}
