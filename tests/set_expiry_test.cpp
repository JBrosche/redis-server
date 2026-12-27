#include "commands.h"
#include "keyspace.h"
#include <gtest/gtest.h>
#include <cstdint>
#include <string>
#include <vector>
 
// tests move the clock with set_time(), so none of them sleeps
namespace {
    constexpr std::int64_t kNow = 1'800'000'000'000; // a realistic Unix time in ms
 
    // Runs one command and returns the raw RESP reply
    std::string run(kv::Keyspace& db, const kv::Command& cmd) {
        std::string out;
        kv::handle_command(cmd, db, out);
        return out;
    }
 
    const std::string kOk = "+OK\r\n";
    const std::string kNull = "$-1\r\n";
    const std::string kSyntax = "-ERR syntax error\r\n";
    const std::string kNotInteger = "-ERR value is not an integer or out of range\r\n";
    const std::string kInvalidExpire = "-ERR invalid expire time in 'set' command\r\n";
}
 
TEST(SetExpiry, EachOptionStoresTheRightDeadline) {
    struct Case { std::string option, value; std::int64_t deadline; };
    const std::vector<Case> cases = {
        {"EX", "10", kNow + 10'000},
        {"PX", "1500", kNow + 1'500},
        {"EXAT", "1800000010", kNow + 10'000},
        {"PXAT", "1800000001500", kNow + 1'500},
        {"px", "1500", kNow + 1'500}, // options ignore case
    };
    for (const Case& c : cases) {
        kv::Keyspace db;
        db.set_time(kNow);
        EXPECT_EQ(run(db, {"SET", "k", "v", c.option, c.value}), kOk) << c.option;
        EXPECT_EQ(db.expires_at("k"), c.deadline) << c.option;
        EXPECT_EQ(run(db, {"GET", "k"}), "$1\r\nv\r\n") << c.option;
 
        db.set_time(c.deadline + 1);
        EXPECT_EQ(run(db, {"GET", "k"}), kNull) << c.option;
    }
}
 
TEST(SetExpiry, NewTimeoutReplacesOldOne) {
    kv::Keyspace db;
    db.set_time(kNow);
    run(db, {"SET", "k", "v", "EX", "10"});
    run(db, {"SET", "k", "v", "EX", "100"});
    EXPECT_EQ(run(db, {"TTL", "k"}), ":100\r\n");
}
 
TEST(SetExpiry, PlainSetClearsTimeout) {
    kv::Keyspace db;
    db.set_time(kNow);
    run(db, {"SET", "k", "v", "EX", "10"});
    run(db, {"SET", "k", "v2"});
    EXPECT_EQ(run(db, {"TTL", "k"}), ":-1\r\n");
}
 
TEST(SetExpiry, KeepttlKeepsTimeoutAndChangesValue) {
    kv::Keyspace db;
    db.set_time(kNow);
    run(db, {"SET", "k", "v", "EX", "10"});
    EXPECT_EQ(run(db, {"SET", "k", "v2", "KEEPTTL"}), kOk);
    EXPECT_EQ(run(db, {"GET", "k"}), "$2\r\nv2\r\n");
    EXPECT_EQ(run(db, {"TTL", "k"}), ":10\r\n");
}
 
TEST(SetExpiry, KeepttlWithNothingToKeep) {
    kv::Keyspace db;
    db.set_time(kNow);
    EXPECT_EQ(run(db, {"SET", "missing", "v", "KEEPTTL"}), kOk);
    EXPECT_EQ(run(db, {"TTL", "missing"}), ":-1\r\n");
 
    // old key expired so its timeout must not carry over
    run(db, {"SET", "k", "v", "EX", "10"});
    db.set_time(kNow + 10'001);
    EXPECT_EQ(run(db, {"SET", "k", "v2", "KEEPTTL"}), kOk);
    EXPECT_EQ(run(db, {"GET", "k"}), "$2\r\nv2\r\n");
    EXPECT_EQ(run(db, {"TTL", "k"}), ":-1\r\n");
}
 
// SET succeeds but the key is already gone when anyone looks
TEST(SetExpiry, AbsoluteTimeInThePast) {
    kv::Keyspace db;
    db.set_time(kNow);
    run(db, {"SET", "k", "old"});
    EXPECT_EQ(run(db, {"SET", "k", "v", "EXAT", "1"}), kOk);
    EXPECT_EQ(run(db, {"GET", "k"}), kNull);
    EXPECT_EQ(run(db, {"SET", "k", "v", "PXAT", "1"}), kOk);
    EXPECT_EQ(run(db, {"EXISTS", "k"}), ":0\r\n");
}
 
TEST(SetExpiry, RepeatedOptionLastValueWins) {
    kv::Keyspace db;
    db.set_time(kNow);
    EXPECT_EQ(run(db, {"SET", "k", "v", "EX", "10", "EX", "20"}), kOk);
    EXPECT_EQ(run(db, {"TTL", "k"}), ":20\r\n");
    EXPECT_EQ(run(db, {"SET", "k", "v", "KEEPTTL", "KEEPTTL"}), kOk);
    EXPECT_EQ(run(db, {"TTL", "k"}), ":20\r\n");
}
 
TEST(SetExpiry, SyntaxErrorsDoNotSet) {
    const std::vector<std::vector<std::string>> bad = {
        {"EX"}, {"PX"}, {"EXAT"}, {"PXAT"}, {"NX", "EX"},           // missing value
        {"EX", "10", "PX", "10"}, {"EX", "10", "EXAT", "10"},       // two kinds
        {"PXAT", "10", "PX", "10"},
        {"KEEPTTL", "EX", "10"}, {"EX", "10", "KEEPTTL"},
        {"EX", "10", "20"}, {"KEEPTTL", "10"},                      // stray value
        {"EX", "abc", "FOO"}, {"EX", "0", "NX", "XX"},              // syntax before number
    };
    for (const auto& options : bad) {
        kv::Keyspace db;
        db.set_time(kNow);
        kv::Command cmd = {"SET", "k", "v"};
        std::string label;
        for (const std::string& option : options) {
            cmd.push_back(option);
            label += option + " ";
        }
        EXPECT_EQ(run(db, cmd), kSyntax) << label;
        EXPECT_EQ(run(db, {"EXISTS", "k"}), ":0\r\n") << label;
    }
}
 
// The key keeps its old value and timeout after an error
TEST(SetExpiry, BadNumbersChangeNothing) {
    struct Case { std::string option, value, reply; };
    const std::vector<Case> cases = {
        {"EX", "abc", kNotInteger},
        {"PX", "", kNotInteger},
        {"EXAT", "1.5", kNotInteger},
        {"PXAT", "9223372036854775808", kNotInteger},
        {"EX", "0", kInvalidExpire},
        {"PX", "-1", kInvalidExpire},
        {"EXAT", "0", kInvalidExpire},
        {"PXAT", "-1", kInvalidExpire},
        {"EX", "9223372036854776", kInvalidExpire},      // * 1000 overflows
        {"EXAT", "9223372036854776", kInvalidExpire},
        {"EX", "9223372036854775", kInvalidExpire},      // + now overflows
        {"PX", "9223372036854775807", kInvalidExpire},
    };
    for (const Case& c : cases) {
        kv::Keyspace db;
        db.set_time(kNow);
        run(db, {"SET", "k", "old", "EX", "10"});
        EXPECT_EQ(run(db, {"SET", "k", "v", c.option, c.value}), c.reply) << c.option << " " << c.value;
        EXPECT_EQ(run(db, {"GET", "k"}), "$3\r\nold\r\n") << c.option << " " << c.value;
        EXPECT_EQ(run(db, {"TTL", "k"}), ":10\r\n") << c.option << " " << c.value;
    }
}
 
TEST(SetExpiry, LargestAbsoluteTimesAreAccepted) {
    kv::Keyspace db;
    db.set_time(kNow);
    EXPECT_EQ(run(db, {"SET", "a", "v", "EXAT", "9223372036854775"}), kOk);
    EXPECT_EQ(run(db, {"SET", "b", "v", "PXAT", "9223372036854775807"}), kOk);
    EXPECT_EQ(run(db, {"EXISTS", "a", "b"}), ":2\r\n");
}
 
TEST(SetExpiry, BlockedByNxKeepsOldTimeout) {
    kv::Keyspace db;
    db.set_time(kNow);
    run(db, {"SET", "k", "old", "EX", "10"});
    EXPECT_EQ(run(db, {"SET", "k", "v", "NX", "EX", "100"}), kNull);
    EXPECT_EQ(run(db, {"GET", "k"}), "$3\r\nold\r\n");
    EXPECT_EQ(run(db, {"TTL", "k"}), ":10\r\n");
}
 
// number is checked even when NX would have blocked the SET, and GET adds no second reply
TEST(SetExpiry, BadNumberIsReportedBeforeNxAndGet) {
    kv::Keyspace db;
    db.set_time(kNow);
    run(db, {"SET", "k", "old"});
    EXPECT_EQ(run(db, {"SET", "k", "v", "NX", "EX", "0"}), kInvalidExpire);
    EXPECT_EQ(run(db, {"SET", "k", "v", "GET", "EX", "abc"}), kNotInteger);
}
 
TEST(SetExpiry, CombinesWithXxAndGet) {
    kv::Keyspace db;
    db.set_time(kNow);
    run(db, {"SET", "k", "old"});
    EXPECT_EQ(run(db, {"SET", "k", "new", "EX", "10", "GET", "XX"}), "$3\r\nold\r\n");
    EXPECT_EQ(run(db, {"GET", "k"}), "$3\r\nnew\r\n");
    EXPECT_EQ(run(db, {"TTL", "k"}), ":10\r\n");
}
 