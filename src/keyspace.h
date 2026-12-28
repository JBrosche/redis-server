#pragma once
#include <string>
#include <unordered_map>
#include <utility>
#include <cstdint>
#include <optional>
#include <cstddef>
#include <variant>
#include <deque>

namespace kv {
    class Keyspace {
        public:
            using Value = std::variant<std::string, std::deque<std::string>, std::unordered_map<std::string, std::string>>;

            void set_time(std::int64_t now_ms);

            // returns nullptr if key is missing, valid until key is changed or removed
            const std::string* get(const std::string& key); 

            Value* find(const std::string& key);

            void set(const std::string& key, Value value); // clears the timeout

            void update(const std::string& key, std::string value); // keeps the timeout

            bool del(const std::string& key);

            bool expire_at(const std::string& key, std::int64_t when_ms); // false if key is missing

            std::optional<std::int64_t> expires_at(const std::string& key);

            std::int64_t now_ms() const;

            std::size_t sweep_expired(std::size_t max_buckets); // checks up to max buckets returns count of removed keys

        private:
            struct Entry {
                Value value;
            };

            void remove_if_expired(const std::string& key);

            std::size_t sweep_bucket_ = 0; // next bucket to check

            std::unordered_map<std::string, Entry> entries_;
            std::unordered_map<std::string, std::int64_t> expires_;
            std::int64_t now_ms_ = 0;
    };
}
