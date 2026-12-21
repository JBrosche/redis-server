#include <gtest/gtest.h>
#include "commands.h"
#include <string>

TEST(Commands, PingPong) {
    std::string out;
    kv::handle_command({"PING"}, out);
    EXPECT_EQ(out, "+PONG\r\n");
}

TEST(Commands, PingMixedCase) {
    std::string out;
    kv::handle_command({"PinG"}, out);
    EXPECT_EQ(out, "+PONG\r\n");
}

TEST(Commands, PingAppend) {
    std::string out = "x";
    kv::handle_command({"PING"}, out);
    EXPECT_EQ(out, "x+PONG\r\n");
}

TEST(Commands, PingWithArgReturnsBulkString) {
    std::string out;
    kv::handle_command({"ping", "hello"}, out);
    EXPECT_EQ(out, "$5\r\nhello\r\n");
}

TEST(Commands, PingError) {
    std::string out;
    kv::handle_command({"PING", "hello", "world"}, out);
    EXPECT_EQ(out, "-ERR wrong number of arguments for 'ping' command\r\n");
}

TEST(Commands, EchoErrorTooManyArgs) {
    std::string out;
    kv::handle_command({"ECHO", "hello", "world"}, out);
    EXPECT_EQ(out, "-ERR wrong number of arguments for 'echo' command\r\n");
}

TEST(Commands, EchoErrorNoArgs) {
    std::string out;
    kv::handle_command({"ECHO"}, out);
    EXPECT_EQ(out, "-ERR wrong number of arguments for 'echo' command\r\n");
}

TEST(Commands, EchoWithSpace) {
    std::string out;
    kv::handle_command({"ECHO", "hello world"}, out);
    EXPECT_EQ(out, "$11\r\nhello world\r\n");
}

TEST(Commands, UnknownCommandNoArgs) {
    std::string out;
    kv::handle_command({"wrong"}, out);
    EXPECT_EQ(out, "-ERR unknown command 'wrong', with args beginning with: \r\n");
}

TEST(Commands, UnknownCommandWithArgs) {
    std::string out;
    kv::handle_command({"wrong", "a", "b"}, out);
    EXPECT_EQ(out, "-ERR unknown command 'wrong', with args beginning with: 'a' 'b' \r\n");
}

TEST(Commands, UnknownCommandTruncatesLongArg) {
    std::string out;
    kv::handle_command({"FOO", std::string(200, 'a'), "b"}, out);
    // First arg is cut to 128 chars; args is now 132 long, so "b" is dropped.
    EXPECT_EQ(out, "-ERR unknown command 'FOO', with args beginning with: '" +
                   std::string(128, 'a') + "' \r\n");
}

TEST(Commands, UnknownCommandTruncatesLaterArgToRemainingRoom) {
    std::string out;
    kv::handle_command({"FOO", "x", std::string(200, 'b'), "c"}, out);
    // After "'x' " (4 chars), only 124 chars are left for the second arg.
    EXPECT_EQ(out, "-ERR unknown command 'FOO', with args beginning with: 'x' '" +
                   std::string(124, 'b') + "' \r\n");
}
