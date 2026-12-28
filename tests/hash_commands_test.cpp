#include <gtest/gtest.h>
#include "commands.h"
#include "keyspace.h"
#include <string>
 
namespace {
    const std::string kWrongType =
        "-WRONGTYPE Operation against a key holding the wrong kind of value\r\n";
 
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
 
TEST(HashCommands, HsetCountsOnlyNewFields) {
    kv::Keyspace db;
    // "a" is given twice: counted once, last value wins
    EXPECT_EQ(run(db, {"HSET", "h", "a", "1", "b", "2", "a", "3"}), ":2\r\n");
    EXPECT_EQ(run(db, {"HGET", "h", "a"}), "$1\r\n3\r\n");
    EXPECT_EQ(run(db, {"HSET", "h", "a", "9", "c", "4"}), ":1\r\n");
    EXPECT_EQ(run(db, {"HGET", "h", "a"}), "$1\r\n9\r\n");
}
 
TEST(HashCommands, HgetMissing) {
    kv::Keyspace db;
    EXPECT_EQ(run(db, {"HGET", "missing", "a"}), "$-1\r\n");
    run(db, {"HSET", "h", "a", "1"});
    EXPECT_EQ(run(db, {"HGET", "h", "zz"}), "$-1\r\n");
}
 
TEST(HashCommands, HdelCountsRemovedFields) {
    kv::Keyspace db;
    EXPECT_EQ(run(db, {"HDEL", "missing", "a"}), ":0\r\n");
    run(db, {"HSET", "h", "a", "1", "b", "2"});
    EXPECT_EQ(run(db, {"HDEL", "h", "a", "a", "zz"}), ":1\r\n");
    EXPECT_EQ(run(db, {"HGET", "h", "a"}), "$-1\r\n");
    EXPECT_EQ(run(db, {"HGET", "h", "b"}), "$1\r\n2\r\n");
}
 
TEST(HashCommands, DeletingLastFieldRemovesKey) {
    kv::Keyspace db;
    run(db, {"HSET", "h", "a", "1", "b", "2"});
    // "a" comes again after the hash is already empty
    EXPECT_EQ(run(db, {"HDEL", "h", "a", "b", "a"}), ":2\r\n");
    EXPECT_EQ(run(db, {"EXISTS", "h"}), ":0\r\n");
    EXPECT_EQ(run(db, {"RPUSH", "h", "x"}), ":1\r\n");
}
 
TEST(HashCommands, Hgetall) {
    kv::Keyspace db;
    EXPECT_EQ(run(db, {"HGETALL", "missing"}), "*0\r\n");
    run(db, {"HSET", "h", "a", "1"});
    EXPECT_EQ(run(db, {"HGETALL", "h"}), "*2\r\n$1\r\na\r\n$1\r\n1\r\n");
}
 
TEST(HashCommands, HgetallTwoFieldsInAnyOrder) {
    kv::Keyspace db;
    run(db, {"HSET", "h", "a", "1", "b", "2"});
    const std::string a = "$1\r\na\r\n$1\r\n1\r\n";
    const std::string b = "$1\r\nb\r\n$1\r\n2\r\n";
    const std::string reply = run(db, {"HGETALL", "h"});
    // doesn't promise a field order
    EXPECT_TRUE(reply == "*4\r\n" + a + b || reply == "*4\r\n" + b + a) << reply;
}
 
TEST(HashCommands, HashCommandsOnOtherTypes) {
    kv::Keyspace db;
    run(db, {"SET", "s", "v"});
    run(db, {"RPUSH", "l", "a"});
    for (const std::string key : {"s", "l"}) {
        EXPECT_EQ(run(db, {"HSET", key, "f", "v"}), kWrongType);
        EXPECT_EQ(run(db, {"HGET", key, "f"}), kWrongType);
        EXPECT_EQ(run(db, {"HDEL", key, "f"}), kWrongType);
        EXPECT_EQ(run(db, {"HGETALL", key}), kWrongType);
    }
}
 
TEST(HashCommands, OtherCommandsOnHashKey) {
    kv::Keyspace db;
    run(db, {"HSET", "h", "a", "1"});
    EXPECT_EQ(run(db, {"GET", "h"}), kWrongType);
    EXPECT_EQ(run(db, {"INCR", "h"}), kWrongType);
    EXPECT_EQ(run(db, {"LPUSH", "h", "x"}), kWrongType);
    EXPECT_EQ(run(db, {"LLEN", "h"}), kWrongType);
    EXPECT_EQ(run(db, {"MGET", "h"}), "*1\r\n$-1\r\n");
    EXPECT_EQ(run(db, {"EXISTS", "h"}), ":1\r\n");
    EXPECT_EQ(run(db, {"SET", "h", "v"}), "+OK\r\n");
    EXPECT_EQ(run(db, {"GET", "h"}), "$1\r\nv\r\n");
}
 
TEST(HashCommands, HsetAndHdelKeepTimeout) {
    kv::Keyspace db;
    run(db, {"HSET", "h", "a", "1", "b", "2"});
    run(db, {"EXPIRE", "h", "100"});
    run(db, {"HSET", "h", "c", "3"});
    run(db, {"HDEL", "h", "a"});
    EXPECT_EQ(run(db, {"TTL", "h"}), ":100\r\n");
}
 
TEST(HashCommands, WrongNumberOfArguments) {
    kv::Keyspace db;
    run(db, {"SET", "s", "v"});
    EXPECT_EQ(run(db, {"HSET", "h", "a"}), arity_error("hset"));
    EXPECT_EQ(run(db, {"HSET", "h", "a", "1", "b"}), arity_error("hset"));
    // arity check comes before the type check
    EXPECT_EQ(run(db, {"HSET", "s", "a", "1", "b"}), arity_error("hset"));
    EXPECT_EQ(run(db, {"HGET", "h"}), arity_error("hget"));
    EXPECT_EQ(run(db, {"HDEL", "h"}), arity_error("hdel"));
    EXPECT_EQ(run(db, {"HGETALL"}), arity_error("hgetall"));
    EXPECT_EQ(run(db, {"HGETALL", "h", "x"}), arity_error("hgetall"));
}
 