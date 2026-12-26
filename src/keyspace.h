#pragma once
#include <string>
#include <unordered_map>
#include <utility>

namespace kv {
    class Keyspace {
        public:
            // returns nullptr if key is missing
            const std::string* get(const std::string& key) const; 

            void set(const std::string& key, std::string value);

            bool del(const std::string& key);

        private:
            struct Entry {
                std::string value;
            };

            std::unordered_map<std::string, Entry> entries_;
    };
}
