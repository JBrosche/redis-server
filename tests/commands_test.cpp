#include <gtest/gtest.h>
#include "commands.h"
#include "keyspace.h"
#include <string>
 
namespace {
    // Runs one command and returns the raw RESP reply
    std::string run(kv::Keyspace& db, const kv::Command& cmd) {
        std::string out;
        kv::handle_command(cmd, db, out);
        return out;
    }
}
 
TEST(Commands, PingPong) {
    kv::Keyspace db;
    EXPECT_EQ(run(db, {"PING"}), "+PONG\r\n");
}
 
TEST(Commands, PingMixedCase) {
    kv::Keyspace db;
    EXPECT_EQ(run(db, {"PinG"}), "+PONG\r\n");
}
 
TEST(Commands, PingAppend) {
    kv::Keyspace db;
    std::string out = "x";
    kv::handle_command({"PING"}, db, out);
    EXPECT_EQ(out, "x+PONG\r\n");
}
 
TEST(Commands, PingWithArgReturnsBulkString) {
    kv::Keyspace db;
    EXPECT_EQ(run(db, {"ping", "hello"}), "$5\r\nhello\r\n");
}
 
TEST(Commands, PingError) {
    kv::Keyspace db;
    EXPECT_EQ(run(db, {"PING", "hello", "world"}), "-ERR wrong number of arguments for 'ping' command\r\n");
}
 
TEST(Commands, EchoErrorTooManyArgs) {
    kv::Keyspace db;
    EXPECT_EQ(run(db, {"ECHO", "hello", "world"}), "-ERR wrong number of arguments for 'echo' command\r\n");
}
 
TEST(Commands, EchoErrorNoArgs) {
    kv::Keyspace db;
    EXPECT_EQ(run(db, {"ECHO"}), "-ERR wrong number of arguments for 'echo' command\r\n");
}
 
TEST(Commands, EchoWithSpace) {
    kv::Keyspace db;
    EXPECT_EQ(run(db, {"ECHO", "hello world"}), "$11\r\nhello world\r\n");
}
 
TEST(Commands, UnknownCommandNoArgs) {
    kv::Keyspace db;
    EXPECT_EQ(run(db, {"wrong"}), "-ERR unknown command 'wrong', with args beginning with: \r\n");
}
 
TEST(Commands, UnknownCommandWithArgs) {
    kv::Keyspace db;
    EXPECT_EQ(run(db, {"wrong", "a", "b"}), "-ERR unknown command 'wrong', with args beginning with: 'a' 'b' \r\n");
}
 
TEST(Commands, UnknownCommandTruncatesLongArg) {
    kv::Keyspace db;
    // First arg is cut to 128 chars; args is now 132 long, so "b" is dropped.
    EXPECT_EQ(run(db, {"FOO", std::string(200, 'a'), "b"}), "-ERR unknown command 'FOO', with args beginning with: '" +
                   std::string(128, 'a') + "' \r\n");
}
 
TEST(Commands, UnknownCommandTruncatesLaterArgToRemainingRoom) {
    kv::Keyspace db;
    // After "'x' " (4 chars), only 124 chars are left for the second arg.
    EXPECT_EQ(run(db, {"FOO", "x", std::string(200, 'b'), "c"}), "-ERR unknown command 'FOO', with args beginning with: 'x' '" +
                   std::string(124, 'b') + "' \r\n");
}
 
TEST(Commands, GetMissingKeyReturnsNull) {
    kv::Keyspace db;
    EXPECT_EQ(run(db, {"GET", "nope"}), "$-1\r\n");
}
 
TEST(Commands, SetThenGet) {
    kv::Keyspace db;
    EXPECT_EQ(run(db, {"SET", "name", "josef"}), "+OK\r\n");
    EXPECT_EQ(run(db, {"GET", "name"}), "$5\r\njosef\r\n");
}
 
TEST(Commands, SetGetMixedCase) {
    kv::Keyspace db;
    EXPECT_EQ(run(db, {"sEt", "name", "josef"}), "+OK\r\n");
    EXPECT_EQ(run(db, {"get", "name"}), "$5\r\njosef\r\n");
}
 
TEST(Commands, KeysAreCaseSensitive) {
    kv::Keyspace db;
    run(db, {"SET", "name", "josef"});
    EXPECT_EQ(run(db, {"GET", "NAME"}), "$-1\r\n");
}
 
TEST(Commands, SetOverwritesOldValue) {
    kv::Keyspace db;
    run(db, {"SET", "age", "22"});
    EXPECT_EQ(run(db, {"SET", "age", "23"}), "+OK\r\n");
    EXPECT_EQ(run(db, {"GET", "age"}), "$2\r\n23\r\n");
}
 
TEST(Commands, SetEmptyValueIsNotNull) {
    kv::Keyspace db;
    run(db, {"SET", "k", ""});
    EXPECT_EQ(run(db, {"GET", "k"}), "$0\r\n\r\n");
}
 
TEST(Commands, SetGetBinarySafe) {
    kv::Keyspace db;
    // The explicit length keeps the zero byte in the middle
    const std::string value("a\r\n\0b", 5);
    run(db, {"SET", "k", value});
    EXPECT_EQ(run(db, {"GET", "k"}), "$5\r\n" + value + "\r\n");
}
 
TEST(Commands, GetWrongNumberOfArgs) {
    kv::Keyspace db;
    const std::string error = "-ERR wrong number of arguments for 'get' command\r\n";
    EXPECT_EQ(run(db, {"GET"}), error);
    EXPECT_EQ(run(db, {"GET", "a", "b"}), error);
}
 
TEST(Commands, SetWrongNumberOfArgs) {
    kv::Keyspace db;
    const std::string error = "-ERR wrong number of arguments for 'set' command\r\n";
    EXPECT_EQ(run(db, {"SET"}), error);
    EXPECT_EQ(run(db, {"SET", "k"}), error);
}
 
TEST(Commands, SetUnknownOptionIsSyntaxErrorAndDoesNotSet) {
    kv::Keyspace db;
    EXPECT_EQ(run(db, {"SET", "k", "v", "junk"}), "-ERR syntax error\r\n");
    EXPECT_EQ(run(db, {"GET", "k"}), "$-1\r\n");
}
 
TEST(Commands, DelCountsOnlyRemovedKeys) {
    kv::Keyspace db;
    run(db, {"MSET", "a", "1", "b", "2"});
    EXPECT_EQ(run(db, {"DEL", "a", "b", "nope"}), ":2\r\n");
    EXPECT_EQ(run(db, {"GET", "a"}), "$-1\r\n");
    EXPECT_EQ(run(db, {"DEL", "a"}), ":0\r\n");
}
 
TEST(Commands, DelCountsDuplicateKeyOnce) {
    kv::Keyspace db;
    run(db, {"SET", "a", "1"});
    EXPECT_EQ(run(db, {"DEL", "a", "a"}), ":1\r\n");
}
 
TEST(Commands, ExistsCountsDuplicateKeyEachTime) {
    kv::Keyspace db;
    run(db, {"SET", "a", "1"});
    EXPECT_EQ(run(db, {"EXISTS", "a", "a", "nope"}), ":2\r\n");
    EXPECT_EQ(run(db, {"EXISTS", "nope"}), ":0\r\n");
}
 
TEST(Commands, MgetKeepsOrderWithNullForMissing) {
    kv::Keyspace db;
    run(db, {"MSET", "a", "1", "c", "3"});
    EXPECT_EQ(run(db, {"MGET", "a", "b", "c"}), "*3\r\n$1\r\n1\r\n$-1\r\n$1\r\n3\r\n");
}
 
TEST(Commands, MsetSetsAllPairs) {
    kv::Keyspace db;
    EXPECT_EQ(run(db, {"MSET", "a", "1", "b", "2"}), "+OK\r\n");
    EXPECT_EQ(run(db, {"MGET", "a", "b"}), "*2\r\n$1\r\n1\r\n$1\r\n2\r\n");
}
 
TEST(Commands, MsetDuplicateKeyLastValueWins) {
    kv::Keyspace db;
    run(db, {"MSET", "a", "1", "a", "2"});
    EXPECT_EQ(run(db, {"GET", "a"}), "$1\r\n2\r\n");
}
 
TEST(Commands, MsetMissingValueSetsNothing) {
    kv::Keyspace db;
    EXPECT_EQ(run(db, {"MSET", "a", "1", "b"}), "-ERR wrong number of arguments for 'mset' command\r\n");
    EXPECT_EQ(run(db, {"EXISTS", "a", "b"}), ":0\r\n");
}
 
TEST(Commands, MultiKeyCommandsWrongNumberOfArgs) {
    kv::Keyspace db;
    EXPECT_EQ(run(db, {"DEL"}), "-ERR wrong number of arguments for 'del' command\r\n");
    EXPECT_EQ(run(db, {"EXISTS"}), "-ERR wrong number of arguments for 'exists' command\r\n");
    EXPECT_EQ(run(db, {"MGET"}), "-ERR wrong number of arguments for 'mget' command\r\n");
    EXPECT_EQ(run(db, {"MSET"}), "-ERR wrong number of arguments for 'mset' command\r\n");
    EXPECT_EQ(run(db, {"MSET", "a"}), "-ERR wrong number of arguments for 'mset' command\r\n");
}
 