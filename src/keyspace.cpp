#include "keyspace.h"

namespace kv {
    const std::string* Keyspace::get(const std::string& key) const {
        auto it = entries_.find(key);

        if (it != entries_.end()) {
            return &it->second.value;
        }

        return nullptr;
    }

    void Keyspace::set(const std::string& key, std::string value) {
        entries_[key].value = std::move(value);
    }

    bool Keyspace::del(const std::string& key) {
        if (auto it = entries_.find(key); it != entries_.end()) {
            entries_.erase(it);
            return true;
        }
        return false;
    }
}
