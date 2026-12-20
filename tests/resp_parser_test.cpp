#include <gtest/gtest.h>
#include "resp_parser.h"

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

