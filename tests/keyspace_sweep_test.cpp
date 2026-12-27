#include "keyspace.h"
#include <gtest/gtest.h>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

// tests move the clock with set_time(), so none of them sleeps
// sweep_expired() returns how many keys it removed. A key that get() removed first is not
// counted, so the return value shows that the sweep itself did the work.
namespace {
    constexpr std::int64_t kNow = 1'000'000;
    constexpr std::size_t kAll = 1'000'000; // far more buckets than any test uses

    // Adds keys prefix0, prefix1, ... that expire at when_ms
    void add_keys(kv::Keyspace& db, const std::string& prefix, int count, std::int64_t when_ms) {
        for (int i = 0; i < count; ++i) {
            const std::string key = prefix + std::to_string(i);
            db.set(key, "v");
            db.expire_at(key, when_ms);
        }
    }
}

TEST(KeyspaceSweep, EmptyKeyspace) {
    kv::Keyspace db;
    db.set_time(kNow);
    EXPECT_EQ(db.sweep_expired(kAll), 0u);
}

TEST(KeyspaceSweep, RemovesOnlyExpiredKeys) {
    kv::Keyspace db;
    db.set_time(kNow);
    add_keys(db, "soon", 100, kNow + 100);
    add_keys(db, "later", 100, kNow + 10'000);
    db.set("forever", "v");

    db.set_time(kNow + 101);
    EXPECT_EQ(db.sweep_expired(kAll), 100u);
    for (int i = 0; i < 100; ++i) {
        EXPECT_EQ(db.get("soon" + std::to_string(i)), nullptr);
        EXPECT_NE(db.get("later" + std::to_string(i)), nullptr);
        EXPECT_EQ(db.expires_at("later" + std::to_string(i)), kNow + 10'000);
    }
    EXPECT_NE(db.get("forever"), nullptr);
}

TEST(KeyspaceSweep, KeepsKeyAtExactDeadline) {
    kv::Keyspace db;
    db.set_time(kNow);
    add_keys(db, "k", 1, kNow + 100);

    db.set_time(kNow + 100);
    EXPECT_EQ(db.sweep_expired(kAll), 0u);
    db.set_time(kNow + 101);
    EXPECT_EQ(db.sweep_expired(kAll), 1u);
}

TEST(KeyspaceSweep, SecondSweepFindsNothing) {
    kv::Keyspace db;
    db.set_time(kNow);
    add_keys(db, "k", 100, kNow + 100);

    db.set_time(kNow + 101);
    EXPECT_EQ(db.sweep_expired(kAll), 100u);
    EXPECT_EQ(db.sweep_expired(kAll), 0u);
}

// one small wave must not do all the work, but many waves must finish it
TEST(KeyspaceSweep, SmallWavesReachEveryKey) {
    kv::Keyspace db;
    db.set_time(kNow);
    add_keys(db, "k", 1000, kNow + 100);

    db.set_time(kNow + 101);
    std::size_t removed = db.sweep_expired(10);
    EXPECT_LT(removed, 1000u);
    for (int wave = 0; wave < 10'000 && removed < 1000; ++wave) {
        removed += db.sweep_expired(10);
    }
    EXPECT_EQ(removed, 1000u);
}

// position has to go back to the start or keys added later are never found
TEST(KeyspaceSweep, StartsOverAfterLastBucket) {
    kv::Keyspace db;
    db.set_time(kNow);
    for (int round = 0; round < 5; ++round) {
        const std::int64_t start = kNow + round * 1000;
        db.set_time(start);
        add_keys(db, "k", 50, start + 100);

        db.set_time(start + 101);
        std::size_t removed = 0;
        for (int wave = 0; wave < 10'000 && removed < 50; ++wave) {
            removed += db.sweep_expired(3);
        }
        EXPECT_EQ(removed, 50u) << "round " << round;
    }
}

// adding keys between waves changes the number of buckets
TEST(KeyspaceSweep, WorksWhileTheMapGrows) {
    kv::Keyspace db;
    db.set_time(kNow);
    add_keys(db, "a", 500, kNow + 100);
    db.set_time(kNow + 101);

    std::size_t removed = 0;
    for (int i = 0; i < 100; ++i) {
        removed += db.sweep_expired(5);
        add_keys(db, "live" + std::to_string(i) + "-", 50, kNow + 1'000'000);
    }
    for (int wave = 0; wave < 100'000 && removed < 500; ++wave) {
        removed += db.sweep_expired(5);
    }
    EXPECT_EQ(removed, 500u);
    EXPECT_NE(db.get("live0-0"), nullptr);
    EXPECT_NE(db.get("live99-49"), nullptr);
}

// swept key must not leave its old timeout behind
TEST(KeyspaceSweep, SweptKeyCanBeReused) {
    kv::Keyspace db;
    db.set_time(kNow);
    add_keys(db, "k", 1, kNow + 100);

    db.set_time(kNow + 101);
    EXPECT_EQ(db.sweep_expired(kAll), 1u);
    db.update("k0", "new");
    EXPECT_EQ(db.expires_at("k0"), std::nullopt);
    EXPECT_NE(db.get("k0"), nullptr);
}
