#include <gtest/gtest.h>
#include <keyspace.h>
#include <string>
#include <unordered_map>

TEST(Keyspace, SetThenGetReturnsValue) {
    kv::Keyspace db;
    db.set("name", "Josef");

    const std::string* result = db.get("name");
    ASSERT_NE(result, nullptr);
    EXPECT_EQ(*result, "Josef");
}

TEST(Keyspace, GetMissingValue) {
    kv::Keyspace db;

    const std::string* result = db.get("name");
    EXPECT_EQ(result, nullptr);
}

TEST(Keyspace, SetOverwrite) {
    kv::Keyspace db;
    db.set("age", "22");
    db.set("age", "23");

    const std::string* result = db.get("age");
    ASSERT_NE(result, nullptr);
    EXPECT_EQ(*result, "23");
}

TEST(Keyspace, SetEmpty) {
    kv::Keyspace db;
    db.set("age", "");

    const std::string* result = db.get("age");
    ASSERT_NE(result, nullptr);
    EXPECT_EQ(*result, "");
}

TEST(Keyspace, DeleteExisting) {
    kv::Keyspace db;
    db.set("age", "23");

    EXPECT_TRUE(db.del("age"));
    EXPECT_EQ(db.get("age"), nullptr);
}

TEST(Keyspace, DeleteMissing) {
    kv::Keyspace db;

    EXPECT_FALSE(db.del("age"));
    EXPECT_EQ(db.get("age"), nullptr);
}
