#include "keyspace.h"
#include <gtest/gtest.h>
#include <cstdint>
#include <optional>
#include <string>

// These tests move the clock with set_time(), so none of them sleeps.
namespace {
    constexpr std::int64_t kNow = 1'000'000;
}

TEST(KeyspaceExpiry, KeyWithoutTimeoutNeverExpires) {
    kv::Keyspace db;
    db.set_time(kNow);
    db.set("k", "v");
    EXPECT_EQ(db.expires_at("k"), std::nullopt);

    db.set_time(kNow * 1000);
    EXPECT_NE(db.get("k"), nullptr);
}

TEST(KeyspaceExpiry, ExpireAtStoresTimeout) {
    kv::Keyspace db;
    db.set_time(kNow);
    db.set("k", "v");

    EXPECT_TRUE(db.expire_at("k", kNow + 100));
    EXPECT_EQ(db.expires_at("k"), kNow + 100);
}

TEST(KeyspaceExpiry, ExpireAtReplacesEarlierTimeout) {
    kv::Keyspace db;
    db.set_time(kNow);
    db.set("k", "v");
    db.expire_at("k", kNow + 100);
    db.expire_at("k", kNow + 500);

    db.set_time(kNow + 200);
    EXPECT_NE(db.get("k"), nullptr);
    EXPECT_EQ(db.expires_at("k"), kNow + 500);
}

TEST(KeyspaceExpiry, ExpireAtMissingKey) {
    kv::Keyspace db;
    db.set_time(kNow);
    EXPECT_FALSE(db.expire_at("k", kNow + 100));

    // The failed call must not leave a timeout behind
    db.set("k", "v");
    EXPECT_EQ(db.expires_at("k"), std::nullopt);
}

// Redis expires a key when now > when, so it is still there at exactly `when`
TEST(KeyspaceExpiry, GetAroundTheDeadline) {
    kv::Keyspace db;
    db.set_time(kNow);
    db.set("k", "v");
    db.expire_at("k", kNow + 100);

    db.set_time(kNow + 100);
    EXPECT_NE(db.get("k"), nullptr);

    db.set_time(kNow + 101);
    EXPECT_EQ(db.get("k"), nullptr);
}

// Setting a timeout that is already due deletes the key at once and succeeds
TEST(KeyspaceExpiry, ExpireAtNowOrPastDeletes) {
    kv::Keyspace db;
    db.set_time(kNow);
    db.set("now", "v");
    db.set("past", "v");

    EXPECT_TRUE(db.expire_at("now", kNow));
    EXPECT_TRUE(db.expire_at("past", kNow - 1));
    EXPECT_EQ(db.get("now"), nullptr);
    EXPECT_EQ(db.get("past"), nullptr);
}

TEST(KeyspaceExpiry, DelExpiredKeyReturnsFalse) {
    kv::Keyspace db;
    db.set_time(kNow);
    db.set("k", "v");
    db.expire_at("k", kNow + 100);

    db.set_time(kNow + 101);
    EXPECT_FALSE(db.del("k"));
}

TEST(KeyspaceExpiry, ExpireAtExpiredKeyReturnsFalse) {
    kv::Keyspace db;
    db.set_time(kNow);
    db.set("k", "v");
    db.expire_at("k", kNow + 100);

    db.set_time(kNow + 101);
    EXPECT_FALSE(db.expire_at("k", kNow + 500));
    EXPECT_EQ(db.get("k"), nullptr);
}

TEST(KeyspaceExpiry, ExpiresAtExpiredKeyIsEmpty) {
    kv::Keyspace db;
    db.set_time(kNow);
    db.set("k", "v");
    db.expire_at("k", kNow + 100);

    db.set_time(kNow + 101);
    EXPECT_EQ(db.expires_at("k"), std::nullopt);
}

TEST(KeyspaceExpiry, SetClearsTimeout) {
    kv::Keyspace db;
    db.set_time(kNow);
    db.set("k", "v");
    db.expire_at("k", kNow + 100);
    db.set("k", "new");
    EXPECT_EQ(db.expires_at("k"), std::nullopt);

    db.set_time(kNow + 101);
    EXPECT_NE(db.get("k"), nullptr);
}

TEST(KeyspaceExpiry, UpdateKeepsTimeout) {
    kv::Keyspace db;
    db.set_time(kNow);
    db.set("k", "1");
    db.expire_at("k", kNow + 100);
    db.update("k", "2");

    const std::string* value = db.get("k");
    ASSERT_NE(value, nullptr);
    EXPECT_EQ(*value, "2");
    EXPECT_EQ(db.expires_at("k"), kNow + 100);
}

// The old timeout must not apply to a new value
TEST(KeyspaceExpiry, UpdateAfterExpiryStartsFresh) {
    kv::Keyspace db;
    db.set_time(kNow);
    db.set("k", "1");
    db.expire_at("k", kNow + 100);

    db.set_time(kNow + 101);
    db.update("k", "2");
    EXPECT_NE(db.get("k"), nullptr);
    EXPECT_EQ(db.expires_at("k"), std::nullopt);
}

TEST(KeyspaceExpiry, DelThenSetHasNoTimeout) {
    kv::Keyspace db;
    db.set_time(kNow);
    db.set("k", "v");
    db.expire_at("k", kNow + 100);
    EXPECT_TRUE(db.del("k"));
    db.update("k", "v2");
    EXPECT_EQ(db.expires_at("k"), std::nullopt);
}
