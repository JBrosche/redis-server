#pragma once
#include <string>
#include <unordered_map>
#include <utility>
#include <cstdint>
#include <optional>

namespace kv {
    class Keyspace {
        public:
            void set_time(std::int64_t now_ms);

            // returns nullptr if key is missing
            const std::string* get(const std::string& key); 

            void set(const std::string& key, std::string value); // clears the timeout

            void update(const std::string& key, std::string value); // keeps the timeout

            bool del(const std::string& key);

            bool expire_at(const std::string& key, std::int64_t when_ms); // false if key is missing

            std::optional<std::int64_t> expires_at(const std::string& key);

            std::int64_t now_ms() const;

        private:
            struct Entry {
                std::string value;
            };

            void remove_if_expired(const std::string& key);

            std::unordered_map<std::string, Entry> entries_;
            std::unordered_map<std::string, std::int64_t> expires_;
            std::int64_t now_ms_ = 0;
    };
}
