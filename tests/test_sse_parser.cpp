/// @file test_sse_parser.cpp
/// @brief Unit tests for the SSEParser.

#include "http/sse_parser.hpp"

#include <catch2/catch_test_macros.hpp>

using peep::SSEParser;

TEST_CASE("SSEParser - single complete event", "[sse]") {
    SSEParser p;
    p.feed("data: hello\n\n");
    auto events = p.get_events();
    REQUIRE(events.size() == 1);
    CHECK(events[0].data == "hello");
    CHECK(events[0].event.empty());
}

TEST_CASE("SSEParser - event with event field", "[sse]") {
    SSEParser p;
    p.feed("event: ping\ndata: pong\n\n");
    auto events = p.get_events();
    REQUIRE(events.size() == 1);
    CHECK(events[0].event == "ping");
    CHECK(events[0].data == "pong");
}

TEST_CASE("SSEParser - multiple events in one feed", "[sse]") {
    SSEParser p;
    p.feed("data: first\n\ndata: second\n\n");
    auto events = p.get_events();
    REQUIRE(events.size() == 2);
    CHECK(events[0].data == "first");
    CHECK(events[1].data == "second");
}

TEST_CASE("SSEParser - partial input across multiple feeds", "[sse]") {
    SSEParser p;
    p.feed("data: hel");
    CHECK(p.get_events().empty());
    p.feed("lo\n");
    CHECK(p.get_events().empty()); // no blank line yet
    p.feed("\n");
    auto events = p.get_events();
    REQUIRE(events.size() == 1);
    CHECK(events[0].data == "hello");
}

TEST_CASE("SSEParser - CRLF line endings", "[sse]") {
    SSEParser p;
    p.feed("data: value\r\n\r\n");
    auto events = p.get_events();
    REQUIRE(events.size() == 1);
    CHECK(events[0].data == "value");
}

TEST_CASE("SSEParser - comment lines are ignored", "[sse]") {
    SSEParser p;
    p.feed(": this is a comment\ndata: real\n\n");
    auto events = p.get_events();
    REQUIRE(events.size() == 1);
    CHECK(events[0].data == "real");
}

TEST_CASE("SSEParser - blank data fields produce no event", "[sse]") {
    SSEParser p;
    p.feed("\n\n"); // two blank lines, no data
    CHECK(p.get_events().empty());
}

TEST_CASE("SSEParser - multi-line data accumulates with newline", "[sse]") {
    SSEParser p;
    p.feed("data: line1\ndata: line2\n\n");
    auto events = p.get_events();
    REQUIRE(events.size() == 1);
    CHECK(events[0].data == "line1\nline2");
}

TEST_CASE("SSEParser - [DONE] sentinel sets is_done", "[sse]") {
    SSEParser p;
    CHECK_FALSE(p.is_done());
    p.feed("data: [DONE]\n\n");
    CHECK(p.is_done());
    auto events = p.get_events();
    REQUIRE(events.size() == 1);
    CHECK(events[0].data == "[DONE]");
}

TEST_CASE("SSEParser - get_events drains internal buffer", "[sse]") {
    SSEParser p;
    p.feed("data: x\n\n");
    REQUIRE(p.get_events().size() == 1);
    CHECK(p.get_events().empty()); // already drained
}

TEST_CASE("SSEParser - leading space after colon is stripped", "[sse]") {
    SSEParser p;
    p.feed("data: with space\n\n");
    auto events = p.get_events();
    REQUIRE(events.size() == 1);
    CHECK(events[0].data == "with space");
}

TEST_CASE("SSEParser - no space after colon", "[sse]") {
    SSEParser p;
    p.feed("data:nospace\n\n");
    auto events = p.get_events();
    REQUIRE(events.size() == 1);
    CHECK(events[0].data == "nospace");
}

TEST_CASE("SSEParser - interleaved events and comments", "[sse]") {
    SSEParser p;
    p.feed(": keepalive\ndata: msg1\n\n: keepalive\ndata: msg2\n\n");
    auto events = p.get_events();
    REQUIRE(events.size() == 2);
    CHECK(events[0].data == "msg1");
    CHECK(events[1].data == "msg2");
}
