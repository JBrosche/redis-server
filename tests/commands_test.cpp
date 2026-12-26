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

TEST(Commands, IncrDecrMissingKeyStartsAtZero) {
    kv::Keyspace db;
    EXPECT_EQ(run(db, {"INCR", "a"}), ":1\r\n");
    EXPECT_EQ(run(db, {"DECR", "b"}), ":-1\r\n");
    EXPECT_EQ(run(db, {"GET", "a"}), "$1\r\n1\r\n");
}

TEST(Commands, IncrDecrExistingValue) {
    kv::Keyspace db;
    run(db, {"SET", "n", "10"});
    EXPECT_EQ(run(db, {"INCR", "n"}), ":11\r\n");
    EXPECT_EQ(run(db, {"DECR", "n"}), ":10\r\n");
    EXPECT_EQ(run(db, {"GET", "n"}), "$2\r\n10\r\n");
}

TEST(Commands, IncrRejectsNonIntegersAndKeepsValue) {
    // Same strictness as Redis: no spaces, '+', leading zeros, or "-0"
    for (const std::string bad : {"", "abc", "12abc", " 5", "5 ", "+5", "05", "-0", "-", "1.5",
                                  "9223372036854775808"}) {
        kv::Keyspace db;
        run(db, {"SET", "n", bad});
        EXPECT_EQ(run(db, {"INCR", "n"}), "-ERR value is not an integer or out of range\r\n") << "value: '" << bad << "'";
        ASSERT_NE(db.get("n"), nullptr);
        EXPECT_EQ(*db.get("n"), bad);
    }
}

TEST(Commands, IncrOverflowKeepsValue) {
    kv::Keyspace db;
    run(db, {"SET", "n", "9223372036854775806"});
    EXPECT_EQ(run(db, {"INCR", "n"}), ":9223372036854775807\r\n");
    EXPECT_EQ(run(db, {"INCR", "n"}), "-ERR increment or decrement would overflow\r\n");
    EXPECT_EQ(run(db, {"GET", "n"}), "$19\r\n9223372036854775807\r\n");
}

TEST(Commands, DecrOverflowKeepsValue) {
    kv::Keyspace db;
    run(db, {"SET", "n", "-9223372036854775807"});
    EXPECT_EQ(run(db, {"DECR", "n"}), ":-9223372036854775808\r\n");
    EXPECT_EQ(run(db, {"DECR", "n"}), "-ERR increment or decrement would overflow\r\n");
    EXPECT_EQ(run(db, {"GET", "n"}), "$20\r\n-9223372036854775808\r\n");
}

TEST(Commands, IncrDecrWrongNumberOfArgs) {
    kv::Keyspace db;
    EXPECT_EQ(run(db, {"INCR"}), "-ERR wrong number of arguments for 'incr' command\r\n");
    EXPECT_EQ(run(db, {"INCR", "a", "b"}), "-ERR wrong number of arguments for 'incr' command\r\n");
    EXPECT_EQ(run(db, {"DECR"}), "-ERR wrong number of arguments for 'decr' command\r\n");
}

TEST(Commands, SetNxOnlySetsMissingKey) {
    kv::Keyspace db;
    EXPECT_EQ(run(db, {"SET", "a", "1", "NX"}), "+OK\r\n");
    EXPECT_EQ(run(db, {"SET", "a", "2", "nx"}), "$-1\r\n");
    EXPECT_EQ(run(db, {"GET", "a"}), "$1\r\n1\r\n");
}

TEST(Commands, SetXxOnlySetsExistingKey) {
    kv::Keyspace db;
    EXPECT_EQ(run(db, {"SET", "a", "1", "XX"}), "$-1\r\n");
    EXPECT_EQ(run(db, {"EXISTS", "a"}), ":0\r\n");
    run(db, {"SET", "a", "1"});
    EXPECT_EQ(run(db, {"SET", "a", "2", "xx"}), "+OK\r\n");
    EXPECT_EQ(run(db, {"GET", "a"}), "$1\r\n2\r\n");
}

TEST(Commands, SetGetRepliesWithOldValue) {
    kv::Keyspace db;
    EXPECT_EQ(run(db, {"SET", "a", "1", "GET"}), "$-1\r\n");
    EXPECT_EQ(run(db, {"SET", "a", "2", "GET"}), "$1\r\n1\r\n");
    EXPECT_EQ(run(db, {"GET", "a"}), "$1\r\n2\r\n");
}

TEST(Commands, SetNxGetRepliesOnceAndRespectsNx) {
    kv::Keyspace db;
    // Missing key: null (no old value), but the key is set
    EXPECT_EQ(run(db, {"SET", "a", "1", "NX", "GET"}), "$-1\r\n");
    EXPECT_EQ(run(db, {"GET", "a"}), "$1\r\n1\r\n");
    // Existing key: the current value, and nothing changes
    EXPECT_EQ(run(db, {"SET", "a", "2", "GET", "NX"}), "$1\r\n1\r\n");
    EXPECT_EQ(run(db, {"GET", "a"}), "$1\r\n1\r\n");
}

TEST(Commands, SetXxGetRepliesOnceAndRespectsXx) {
    kv::Keyspace db;
    EXPECT_EQ(run(db, {"SET", "a", "1", "XX", "GET"}), "$-1\r\n");
    EXPECT_EQ(run(db, {"EXISTS", "a"}), ":0\r\n");
    run(db, {"SET", "a", "1"});
    EXPECT_EQ(run(db, {"SET", "a", "2", "XX", "GET"}), "$1\r\n1\r\n");
    EXPECT_EQ(run(db, {"GET", "a"}), "$1\r\n2\r\n");
}

TEST(Commands, SetBadOptionsAreSyntaxErrorsAndDoNotSet) {
    kv::Keyspace db;
    EXPECT_EQ(run(db, {"SET", "a", "1", "NX", "XX"}), "-ERR syntax error\r\n");
    EXPECT_EQ(run(db, {"SET", "a", "1", "XX", "NX"}), "-ERR syntax error\r\n");
    EXPECT_EQ(run(db, {"SET", "a", "1", "GET", "junk"}), "-ERR syntax error\r\n");
    EXPECT_EQ(run(db, {"EXISTS", "a"}), ":0\r\n");
}

TEST(Commands, SetRepeatedOptionIsAllowed) {
    kv::Keyspace db;
    EXPECT_EQ(run(db, {"SET", "a", "1", "NX", "NX"}), "+OK\r\n");
}
