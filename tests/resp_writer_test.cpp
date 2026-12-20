#include <gtest/gtest.h>
#include "resp_writer.h"
#include <string>
#include <cstdint>

TEST(RespWriter, WritesSimpleString) {
    std::string out;
    kv::write_simple_string(out, "PONG");
    EXPECT_EQ(out, "+PONG\r\n");
}

TEST(RespWriter, WritesError) {
    std::string out;
    kv::write_error(out, "ERR unknown command 'GRR'");
    EXPECT_EQ(out, "-ERR unknown command 'GRR'\r\n");
}

TEST(RespWriter, ErrorSanitizing) {
    std::string out;
    kv::write_error(out, "ERR a\r\nb");
    EXPECT_EQ(out, "-ERR a  b\r\n");
}

TEST(RespWriter, WritesInteger) {
    std::string out;
    kv::write_integer(out, 23);
    EXPECT_EQ(out, ":23\r\n");
}

TEST(RespWriter, WritesZero) {
    std::string out;
    kv::write_integer(out, 0);
    EXPECT_EQ(out, ":0\r\n");
}

TEST(RespWriter, WritesMaximumInteger) {
    std::string out;
    kv::write_integer(out, INT64_MAX);
    EXPECT_EQ(out, ":9223372036854775807\r\n");
}

TEST(RespWriter, WritesNegativeInteger) {
    std::string out;
    kv::write_integer(out, -23);
    EXPECT_EQ(out, ":-23\r\n");
}

TEST(RespWriter, WritesBulkString) {
    std::string out;
    kv::write_bulk_string(out, "PONG");
    EXPECT_EQ(out, "$4\r\nPONG\r\n");
}

TEST(RespWriter, WritesEmptyBulkString) {
    std::string out;
    kv::write_bulk_string(out, "");
    EXPECT_EQ(out, "$0\r\n\r\n");
}

TEST(RespWriter, WritesBulkStringWithEmbeddedCrlf) {
    std::string out;
    kv::write_bulk_string(out, "a\r\nb");
    EXPECT_EQ(out, "$4\r\na\r\nb\r\n");
}

TEST(RespWriter, WritesNull) {
    std::string out;
    kv::write_null(out);
    EXPECT_EQ(out, "$-1\r\n");
}

TEST(RespWriter, WritesArrayHeader) {
    std::string out;
    kv::write_array_header(out, 2);
    EXPECT_EQ(out, "*2\r\n");
}

TEST(RespWriter, WritesArrayHeaderWithBulkStrings) {
    std::string out;
    kv::write_array_header(out, 2);
    kv::write_bulk_string(out, "foo");
    kv::write_bulk_string(out, "bar");
    EXPECT_EQ(out, "*2\r\n$3\r\nfoo\r\n$3\r\nbar\r\n");
}

TEST(RespWriter, WritesErrorOnBuffer) {
    std::string out = "a\nb";
    kv::write_error(out, "ERR a\r\nb");
    EXPECT_EQ(out, "a\nb-ERR a  b\r\n");
}
