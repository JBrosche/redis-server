#include <gtest/gtest.h>
#include "commands.h"
#include "keyspace.h"
#include <string>
 
namespace {
    const std::string kWrongType =
        "-WRONGTYPE Operation against a key holding the wrong kind of value\r\n";
    const std::string kNotInteger = "-ERR value is not an integer or out of range\r\n";
    const std::string kNotPositive = "-ERR value is out of range, must be positive\r\n";
 
    // runs one command and returns the raw RESP reply
    std::string run(kv::Keyspace& db, const kv::Command& cmd) {
        std::string out;
        kv::handle_command(cmd, db, out);
        return out;
    }
 
    std::string arity_error(const std::string& name) {
        return "-ERR wrong number of arguments for '" + name + "' command\r\n";
    }
}
 
// LPUSH, RPUSH, LLEN
 
TEST(ListCommands, RpushAppendsInOrder) {
    kv::Keyspace db;
    EXPECT_EQ(run(db, {"RPUSH", "l", "a", "b"}), ":2\r\n");
    EXPECT_EQ(run(db, {"RPUSH", "l", "c"}), ":3\r\n");
    EXPECT_EQ(run(db, {"LRANGE", "l", "0", "-1"}),
              "*3\r\n$1\r\na\r\n$1\r\nb\r\n$1\r\nc\r\n");
}
 
TEST(ListCommands, LpushPushesOneAtATimeSoOrderIsReversed) {
    kv::Keyspace db;
    EXPECT_EQ(run(db, {"LPUSH", "l", "a", "b", "c"}), ":3\r\n");
    EXPECT_EQ(run(db, {"LRANGE", "l", "0", "-1"}),
              "*3\r\n$1\r\nc\r\n$1\r\nb\r\n$1\r\na\r\n");
}
 
TEST(ListCommands, Llen) {
    kv::Keyspace db;
    EXPECT_EQ(run(db, {"LLEN", "l"}), ":0\r\n");
    run(db, {"RPUSH", "l", "a", "b"});
    EXPECT_EQ(run(db, {"LLEN", "l"}), ":2\r\n");
}
 
// LPOP, RPOP
 
TEST(ListCommands, PopWithoutCountRepliesWithBulkString) {
    kv::Keyspace db;
    run(db, {"RPUSH", "l", "a", "b", "c"});
    EXPECT_EQ(run(db, {"LPOP", "l"}), "$1\r\na\r\n");
    EXPECT_EQ(run(db, {"RPOP", "l"}), "$1\r\nc\r\n");
    EXPECT_EQ(run(db, {"LLEN", "l"}), ":1\r\n");
}
 
TEST(ListCommands, PopWithCountRepliesWithArray) {
    kv::Keyspace db;
    run(db, {"RPUSH", "l", "a", "b", "c", "d"});
    EXPECT_EQ(run(db, {"LPOP", "l", "1"}), "*1\r\n$1\r\na\r\n");
    // RPOP replies in pop order: last element first
    EXPECT_EQ(run(db, {"RPOP", "l", "2"}), "*2\r\n$1\r\nd\r\n$1\r\nc\r\n");
}
 
TEST(ListCommands, PopCountLargerThanListPopsEverything) {
    kv::Keyspace db;
    run(db, {"RPUSH", "l", "a", "b"});
    EXPECT_EQ(run(db, {"LPOP", "l", "9223372036854775807"}),
              "*2\r\n$1\r\na\r\n$1\r\nb\r\n");
    EXPECT_EQ(run(db, {"EXISTS", "l"}), ":0\r\n");
}
 
TEST(ListCommands, PopMissingKey) {
    kv::Keyspace db;
    EXPECT_EQ(run(db, {"LPOP", "l"}), "$-1\r\n");
    EXPECT_EQ(run(db, {"RPOP", "l"}), "$-1\r\n");
    // With a count the null is a null array
    EXPECT_EQ(run(db, {"LPOP", "l", "2"}), "*-1\r\n");
    EXPECT_EQ(run(db, {"RPOP", "l", "0"}), "*-1\r\n");
}
 
TEST(ListCommands, PopCountZeroRepliesEmptyArrayAndKeepsList) {
    kv::Keyspace db;
    run(db, {"RPUSH", "l", "a"});
    EXPECT_EQ(run(db, {"LPOP", "l", "0"}), "*0\r\n");
    EXPECT_EQ(run(db, {"LLEN", "l"}), ":1\r\n");
}
 
TEST(ListCommands, PopBadCount) {
    kv::Keyspace db;
    run(db, {"RPUSH", "l", "a"});
    EXPECT_EQ(run(db, {"LPOP", "l", "-1"}), kNotPositive);
    EXPECT_EQ(run(db, {"RPOP", "l", "abc"}), kNotPositive);
    EXPECT_EQ(run(db, {"LPOP", "missing", "abc"}), kNotPositive);
    EXPECT_EQ(run(db, {"LLEN", "l"}), ":1\r\n");
}
 
TEST(ListCommands, PoppingLastElementRemovesKey) {
    kv::Keyspace db;
    run(db, {"RPUSH", "l", "a"});
    run(db, {"LPOP", "l"});
    EXPECT_EQ(run(db, {"EXISTS", "l"}), ":0\r\n");
    // The name is free again for any type
    EXPECT_EQ(run(db, {"INCR", "l"}), ":1\r\n");
}
 
// LRANGE
 
TEST(ListCommands, LrangeIndexes) {
    kv::Keyspace db;
    run(db, {"RPUSH", "l", "a", "b", "c"});
    const std::string all = "*3\r\n$1\r\na\r\n$1\r\nb\r\n$1\r\nc\r\n";
    EXPECT_EQ(run(db, {"LRANGE", "l", "1", "1"}), "*1\r\n$1\r\nb\r\n");
    EXPECT_EQ(run(db, {"LRANGE", "l", "-2", "-1"}), "*2\r\n$1\r\nb\r\n$1\r\nc\r\n");
    EXPECT_EQ(run(db, {"LRANGE", "l", "-100", "100"}), all);
    EXPECT_EQ(run(db, {"LRANGE", "l", "-9223372036854775808", "9223372036854775807"}), all);
}
 
TEST(ListCommands, LrangeEmptyRanges) {
    kv::Keyspace db;
    run(db, {"RPUSH", "l", "a", "b", "c"});
    EXPECT_EQ(run(db, {"LRANGE", "l", "2", "1"}), "*0\r\n");
    EXPECT_EQ(run(db, {"LRANGE", "l", "3", "5"}), "*0\r\n");
    EXPECT_EQ(run(db, {"LRANGE", "l", "0", "-4"}), "*0\r\n");
    EXPECT_EQ(run(db, {"LRANGE", "missing", "0", "-1"}), "*0\r\n");
}
 
TEST(ListCommands, LrangeBadIndexIsCheckedBeforeTheKey) {
    kv::Keyspace db;
    run(db, {"SET", "s", "v"});
    EXPECT_EQ(run(db, {"LRANGE", "missing", "x", "1"}), kNotInteger);
    EXPECT_EQ(run(db, {"LRANGE", "s", "0", "x"}), kNotInteger);
}
 
// type checks
 
TEST(ListCommands, ListCommandsOnStringKey) {
    kv::Keyspace db;
    run(db, {"SET", "s", "v"});
    EXPECT_EQ(run(db, {"LPUSH", "s", "a"}), kWrongType);
    EXPECT_EQ(run(db, {"RPUSH", "s", "a"}), kWrongType);
    EXPECT_EQ(run(db, {"LPOP", "s"}), kWrongType);
    EXPECT_EQ(run(db, {"RPOP", "s", "0"}), kWrongType);
    EXPECT_EQ(run(db, {"LLEN", "s"}), kWrongType);
    EXPECT_EQ(run(db, {"LRANGE", "s", "0", "-1"}), kWrongType);
    EXPECT_EQ(run(db, {"GET", "s"}), "$1\r\nv\r\n");
}
 
TEST(ListCommands, StringCommandsOnListKey) {
    kv::Keyspace db;
    run(db, {"RPUSH", "l", "a"});
    run(db, {"SET", "s", "v"});
    EXPECT_EQ(run(db, {"GET", "l"}), kWrongType);
    EXPECT_EQ(run(db, {"INCR", "l"}), kWrongType);
    EXPECT_EQ(run(db, {"DECR", "l"}), kWrongType);
    // MGET never fails: a key of another type reads as null
    EXPECT_EQ(run(db, {"MGET", "l", "s"}), "*2\r\n$-1\r\n$1\r\nv\r\n");
    EXPECT_EQ(run(db, {"LLEN", "l"}), ":1\r\n");
}
 
TEST(ListCommands, SetOnListKey) {
    kv::Keyspace db;
    run(db, {"RPUSH", "l", "a"});
    EXPECT_EQ(run(db, {"SET", "l", "v", "NX"}), "$-1\r\n");
    EXPECT_EQ(run(db, {"SET", "l", "v", "GET"}), kWrongType);
    EXPECT_EQ(run(db, {"LLEN", "l"}), ":1\r\n"); // SET GET changed nothing
    EXPECT_EQ(run(db, {"SET", "l", "v", "XX"}), "+OK\r\n");
    EXPECT_EQ(run(db, {"GET", "l"}), "$1\r\nv\r\n");
}
 
TEST(ListCommands, GenericCommandsSeeListKeys) {
    kv::Keyspace db;
    run(db, {"RPUSH", "l", "a"});
    EXPECT_EQ(run(db, {"EXISTS", "l"}), ":1\r\n");
    EXPECT_EQ(run(db, {"TTL", "l"}), ":-1\r\n");
    EXPECT_EQ(run(db, {"DEL", "l"}), ":1\r\n");
    EXPECT_EQ(run(db, {"EXISTS", "l"}), ":0\r\n");
}
 
// expiry
 
TEST(ListCommands, PushAndPopKeepTimeout) {
    kv::Keyspace db;
    run(db, {"RPUSH", "l", "a", "b"});
    run(db, {"EXPIRE", "l", "100"});
    run(db, {"RPUSH", "l", "c"});
    run(db, {"LPOP", "l"});
    EXPECT_EQ(run(db, {"TTL", "l"}), ":100\r\n");
}
 
TEST(ListCommands, NewListDoesNotInheritOldTimeout) {
    kv::Keyspace db;
    run(db, {"RPUSH", "l", "a"});
    run(db, {"EXPIRE", "l", "100"});
    run(db, {"LPOP", "l"});
    run(db, {"RPUSH", "l", "b"});
    EXPECT_EQ(run(db, {"TTL", "l"}), ":-1\r\n");
}
 
TEST(ListCommands, PushOnExpiredKeyStartsNewList) {
    kv::Keyspace db;
    db.set_time(1000);
    run(db, {"RPUSH", "l", "old"});
    run(db, {"EXPIRE", "l", "1"});
    db.set_time(2001);
    EXPECT_EQ(run(db, {"RPUSH", "l", "new"}), ":1\r\n");
    EXPECT_EQ(run(db, {"TTL", "l"}), ":-1\r\n");
}
 
// arity
 
TEST(ListCommands, WrongNumberOfArguments) {
    kv::Keyspace db;
    EXPECT_EQ(run(db, {"LPUSH", "l"}), arity_error("lpush"));
    EXPECT_EQ(run(db, {"RPUSH", "l"}), arity_error("rpush"));
    EXPECT_EQ(run(db, {"LPOP"}), arity_error("lpop"));
    EXPECT_EQ(run(db, {"LPOP", "l", "1", "2"}), arity_error("lpop"));
    EXPECT_EQ(run(db, {"RPOP"}), arity_error("rpop"));
    EXPECT_EQ(run(db, {"RPOP", "l", "1", "2"}), arity_error("rpop"));
    EXPECT_EQ(run(db, {"LLEN"}), arity_error("llen"));
    EXPECT_EQ(run(db, {"LRANGE", "l", "0"}), arity_error("lrange"));
}
 