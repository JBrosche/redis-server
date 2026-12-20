#include <gtest/gtest.h>
#include "resp_parser.h"
#include <string>
#include <variant>

namespace {
    // Helpers so each test is short. They live only in this test file.
    bool isPending(const kv::ParseResult& r) {
        return std::holds_alternative<std::monostate>(r);
    }

    // Checks that r is a Command equal to `expected`.
    void expectCommand(const kv::ParseResult& r, const kv::Command& expected) {
        ASSERT_TRUE(std::holds_alternative<kv::Command>(r)) << "expected a Command";
        EXPECT_EQ(std::get<kv::Command>(r), expected);
    }

    // Feeds `input` to a fresh parser and checks the first result is this exact error.
    void expectError(const std::string& input, const std::string& message) {
        kv::RespParser p;
        p.feed(input);
        auto r = p.next();
        ASSERT_TRUE(std::holds_alternative<kv::ParseError>(r)) << "expected a ParseError";
        EXPECT_EQ(std::get<kv::ParseError>(r).message, message);
    }
}

TEST(RespParser, ParsesSimpleArray) {
    kv::RespParser p;
    p.feed("*1\r\n$4\r\nPING\r\n");
    auto r = p.next();
    ASSERT_TRUE(std::holds_alternative<kv::Command>(r));
    EXPECT_EQ(std::get<kv::Command>(r), (kv::Command{"PING"}));
}

TEST(RespParser, ParsesGet) {
    kv::RespParser p;
    p.feed("*2\r\n$3\r\nGET\r\n$3\r\nfoo\r\n");
    auto r = p.next();
    ASSERT_TRUE(std::holds_alternative<kv::Command>(r));
    EXPECT_EQ(std::get<kv::Command>(r), (kv::Command{"GET", "foo"}));
}

TEST(RespParser, ParsesSet) {
    kv::RespParser p;
    p.feed("*3\r\n$3\r\nSET\r\n$3\r\nfoo\r\n$3\r\nbar\r\n");
    auto r = p.next();
    ASSERT_TRUE(std::holds_alternative<kv::Command>(r));
    EXPECT_EQ(std::get<kv::Command>(r), (kv::Command{"SET", "foo", "bar"}));
}

TEST(RespParser, ParsesValueWithSpaces) {
    kv::RespParser p;
    p.feed("*3\r\n$3\r\nSET\r\n$8\r\ngreeting\r\n$11\r\nhello world\r\n");
    auto r = p.next();
    ASSERT_TRUE(std::holds_alternative<kv::Command>(r));
    EXPECT_EQ(std::get<kv::Command>(r), (kv::Command{"SET", "greeting", "hello world"}));
}

TEST(RespParser, ParsesSetWithExpiry) {
    kv::RespParser p;
    p.feed("*5\r\n$3\r\nSET\r\n$3\r\nfoo\r\n$3\r\nbar\r\n$2\r\nEX\r\n$2\r\n10\r\n");
    auto r = p.next();
    ASSERT_TRUE(std::holds_alternative<kv::Command>(r));
    EXPECT_EQ(std::get<kv::Command>(r), (kv::Command{"SET", "foo", "bar", "EX", "10"}));
}

TEST(RespParser, ParsesEmptyValue) {
    kv::RespParser p;
    p.feed("*3\r\n$3\r\nSET\r\n$3\r\nfoo\r\n$0\r\n\r\n");
    auto r = p.next();
    ASSERT_TRUE(std::holds_alternative<kv::Command>(r));
    EXPECT_EQ(std::get<kv::Command>(r), (kv::Command{"SET", "foo", ""}));
}

TEST(RespParser, ParsesHset) {
    kv::RespParser p;
    p.feed("*4\r\n$4\r\nHSET\r\n$6\r\nuser:1\r\n$4\r\nname\r\n$5\r\nalice\r\n");
    auto r = p.next();
    ASSERT_TRUE(std::holds_alternative<kv::Command>(r));
    EXPECT_EQ(std::get<kv::Command>(r), (kv::Command{"HSET", "user:1", "name", "alice"}));
}

TEST(RespParser, EmptyBufferIsPending) {
    kv::RespParser p;
    EXPECT_TRUE(isPending(p.next()));
}

TEST(RespParser, PartialReadThenRest) {
    kv::RespParser p;
    p.feed("*1\r\n$4\r\nPI");
    EXPECT_TRUE(isPending(p.next()));
    p.feed("NG\r\n");
    expectCommand(p.next(), {"PING"});
}

TEST(RespParser, DataPresentButTrailingCrlfMissingIsPending) {
    kv::RespParser p;
    p.feed("*1\r\n$4\r\nPING");          // all 4 data bytes, but not the \r\n yet
    EXPECT_TRUE(isPending(p.next()));
    p.feed("\r\n");
    expectCommand(p.next(), {"PING"});
}

TEST(RespParser, InlineCommand) {
    kv::RespParser p;
    p.feed("SET foo bar\r\n");
    expectCommand(p.next(), {"SET", "foo", "bar"});
}

TEST(RespParserErrors, MultibulkCountNotANumber) {
    expectError("*abc\r\n", "Protocol error: invalid multibulk length");
}

TEST(RespParserErrors, MultibulkCountTrailingJunk) {
    expectError("*3x\r\n", "Protocol error: invalid multibulk length");
}

TEST(RespParserErrors, MultibulkCountTooLarge) {
    expectError("*3000000000\r\n", "Protocol error: invalid multibulk length");
}

TEST(RespParserErrors, ExpectedDollar) {
    expectError("*1\r\n:4\r\n", "Protocol error: expected '$', got ':'");
}

TEST(RespParserErrors, BulkLengthNotANumber) {
    expectError("*1\r\n$abc\r\n", "Protocol error: invalid bulk length");
}

TEST(RespParserErrors, BulkLengthNegative) {
    expectError("*1\r\n$-1\r\n", "Protocol error: invalid bulk length");
}

TEST(RespParserErrors, BulkLengthOver512MB) {
    expectError("*1\r\n$536870913\r\n", "Protocol error: invalid bulk length");
}

TEST(RespParserErrors, InlineLineTooLong) {
    expectError(std::string(70000, 'a'), "Protocol error: too big inline request");
}

TEST(RespParserErrors, MultibulkHeaderTooLong) {
    expectError("*" + std::string(70000, '1'), "Protocol error: too big mbulk count string");
}

TEST(RespParserErrors, BulkHeaderTooLong) {
    expectError("*1\r\n$" + std::string(70000, '1'), "Protocol error: too big bulk count string");
}