#include "commands.h"
#include "keyspace.h"
#include <gtest/gtest.h>
#include <cstdint>
#include <string>
 
// these tests move the clock with set_time() so none of them sleeps
namespace {
    constexpr std::int64_t kNow = 1'800'000'000'000; // a realistic Unix time in ms
 
    // Runs one command and returns the raw RESP reply
    std::string run(kv::Keyspace& db, const kv::Command& cmd) {
        std::string out;
        kv::handle_command(cmd, db, out);
        return out;
    }
 
    const std::string kNotInteger = "-ERR value is not an integer or out of range\r\n";
    const std::string kInvalidExpire = "-ERR invalid expire time in 'expire' command\r\n";
}
 
TEST(ExpiryCommands, TtlMissingKeyAndNoTimeout) {
    kv::Keyspace db;
    db.set_time(kNow);
    EXPECT_EQ(run(db, {"TTL", "k"}), ":-2\r\n");
 
    run(db, {"SET", "k", "v"});
    EXPECT_EQ(run(db, {"TTL", "k"}), ":-1\r\n");
}
 
TEST(ExpiryCommands, ExpireThenTtlThenGone) {
    kv::Keyspace db;
    db.set_time(kNow);
    run(db, {"SET", "k", "v"});
    EXPECT_EQ(run(db, {"EXPIRE", "k", "10"}), ":1\r\n");
    EXPECT_EQ(run(db, {"TTL", "k"}), ":10\r\n");
 
    db.set_time(kNow + 10'000);
    EXPECT_EQ(run(db, {"GET", "k"}), "$1\r\nv\r\n"); // still there at the deadline
 
    db.set_time(kNow + 10'001);
    EXPECT_EQ(run(db, {"GET", "k"}), "$-1\r\n");
    EXPECT_EQ(run(db, {"TTL", "k"}), ":-2\r\n");
}
 
TEST(ExpiryCommands, TtlRoundsToNearestSecond) {
    kv::Keyspace db;
    db.set_time(kNow);
    run(db, {"SET", "k", "v"});
    run(db, {"EXPIRE", "k", "10"});
 
    db.set_time(kNow + 500); // 9,500 ms left
    EXPECT_EQ(run(db, {"TTL", "k"}), ":10\r\n");
    db.set_time(kNow + 501); // 9,499 ms left
    EXPECT_EQ(run(db, {"TTL", "k"}), ":9\r\n");
    db.set_time(kNow + 9'501); // 499 ms left
    EXPECT_EQ(run(db, {"TTL", "k"}), ":0\r\n");
}
 
TEST(ExpiryCommands, ExpireMissingKey) {
    kv::Keyspace db;
    db.set_time(kNow);
    EXPECT_EQ(run(db, {"EXPIRE", "k", "10"}), ":0\r\n");
}
 
TEST(ExpiryCommands, ExpireReplacesEarlierTimeout) {
    kv::Keyspace db;
    db.set_time(kNow);
    run(db, {"SET", "k", "v"});
    run(db, {"EXPIRE", "k", "10"});
    EXPECT_EQ(run(db, {"EXPIRE", "k", "100"}), ":1\r\n");
    EXPECT_EQ(run(db, {"TTL", "k"}), ":100\r\n");
}
 
TEST(ExpiryCommands, ExpireZeroOrNegativeDeletesNow) {
    for (const std::string seconds : {"0", "-1", "-9223372036854775"}) {
        kv::Keyspace db;
        db.set_time(kNow);
        run(db, {"SET", "k", "v"});
        EXPECT_EQ(run(db, {"EXPIRE", "k", seconds}), ":1\r\n") << seconds;
        EXPECT_EQ(run(db, {"EXISTS", "k"}), ":0\r\n") << seconds;
    }
}
 
// whole reply is compared so a second reply or a typo fails too
TEST(ExpiryCommands, ExpireRejectsNonIntegers) {
    kv::Keyspace db;
    db.set_time(kNow);
    run(db, {"SET", "k", "v"});
    for (const std::string bad : {"abc", "", "1.5", " 1", "+1", "9223372036854775808"}) {
        EXPECT_EQ(run(db, {"EXPIRE", "k", bad}), kNotInteger) << bad;
    }
    EXPECT_EQ(run(db, {"TTL", "k"}), ":-1\r\n");
}
 
TEST(ExpiryCommands, ExpireRejectsTimesThatOverflow) {
    kv::Keyspace db;
    db.set_time(kNow);
    run(db, {"SET", "k", "v"});
    // first three overflow the multiply the last one overflows the add
    for (const std::string bad : {"9223372036854775807", "9223372036854776",
                                  "-9223372036854776", "9223372036854775"}) {
        EXPECT_EQ(run(db, {"EXPIRE", "k", bad}), kInvalidExpire) << bad;
    }
    EXPECT_EQ(run(db, {"TTL", "k"}), ":-1\r\n");
}
 
TEST(ExpiryCommands, ExpireAcceptsLargeTime) {
    kv::Keyspace db;
    db.set_time(kNow);
    run(db, {"SET", "k", "v"});
    EXPECT_EQ(run(db, {"EXPIRE", "k", "9220000000000000"}), ":1\r\n");
    EXPECT_EQ(run(db, {"TTL", "k"}), ":9220000000000000\r\n");
}
 
// bad number is reported even when the key is missing
TEST(ExpiryCommands, ExpireChecksNumberBeforeKey) {
    kv::Keyspace db;
    db.set_time(kNow);
    EXPECT_EQ(run(db, {"EXPIRE", "missing", "abc"}), kNotInteger);
    EXPECT_EQ(run(db, {"EXPIRE", "missing", "9223372036854775807"}), kInvalidExpire);
}
 
TEST(ExpiryCommands, IncrKeepsTimeoutAndSetClearsIt) {
    kv::Keyspace db;
    db.set_time(kNow);
    run(db, {"SET", "n", "5"});
    run(db, {"EXPIRE", "n", "10"});
    EXPECT_EQ(run(db, {"INCR", "n"}), ":6\r\n");
    EXPECT_EQ(run(db, {"DECR", "n"}), ":5\r\n");
    EXPECT_EQ(run(db, {"TTL", "n"}), ":10\r\n");
 
    run(db, {"SET", "n", "1"});
    EXPECT_EQ(run(db, {"TTL", "n"}), ":-1\r\n");
}
 
TEST(ExpiryCommands, IncrOnExpiredKeyStartsOver) {
    kv::Keyspace db;
    db.set_time(kNow);
    run(db, {"SET", "n", "5"});
    run(db, {"EXPIRE", "n", "10"});
 
    db.set_time(kNow + 10'001);
    EXPECT_EQ(run(db, {"INCR", "n"}), ":1\r\n");
    EXPECT_EQ(run(db, {"TTL", "n"}), ":-1\r\n");
}
 
TEST(ExpiryCommands, OtherCommandsTreatExpiredKeyAsMissing) {
    kv::Keyspace db;
    db.set_time(kNow);
    run(db, {"MSET", "a", "1", "b", "2"});
    run(db, {"EXPIRE", "a", "10"});
 
    db.set_time(kNow + 10'001);
    EXPECT_EQ(run(db, {"MGET", "a", "b"}), "*2\r\n$-1\r\n$1\r\n2\r\n");
    EXPECT_EQ(run(db, {"EXISTS", "a", "b"}), ":1\r\n");
    EXPECT_EQ(run(db, {"DEL", "a", "b"}), ":1\r\n");
}
 
TEST(ExpiryCommands, SetNxAfterExpirySets) {
    kv::Keyspace db;
    db.set_time(kNow);
    run(db, {"SET", "k", "old"});
    run(db, {"EXPIRE", "k", "10"});
    EXPECT_EQ(run(db, {"SET", "k", "new", "NX"}), "$-1\r\n");
 
    db.set_time(kNow + 10'001);
    EXPECT_EQ(run(db, {"SET", "k", "new", "NX"}), "+OK\r\n");
    EXPECT_EQ(run(db, {"TTL", "k"}), ":-1\r\n");
}
 
TEST(ExpiryCommands, WrongNumberOfArgs) {
    kv::Keyspace db;
    db.set_time(kNow);
    const std::string ttl = "-ERR wrong number of arguments for 'ttl' command\r\n";
    const std::string expire = "-ERR wrong number of arguments for 'expire' command\r\n";
    EXPECT_EQ(run(db, {"TTL"}), ttl);
    EXPECT_EQ(run(db, {"TTL", "a", "b"}), ttl);
    EXPECT_EQ(run(db, {"EXPIRE"}), expire);
    EXPECT_EQ(run(db, {"EXPIRE", "k"}), expire);
}
 