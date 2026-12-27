#include "keyspace.h"

namespace kv {
    void Keyspace::remove_if_expired(const std::string& key) {
        auto it = expires_.find(key);

        if (it != expires_.end()) {
            std::int64_t deadline = it->second;
            if (deadline < now_ms_) {
                expires_.erase(it);
                entries_.erase(key);
            }
        }
    }

    void Keyspace::set_time(std::int64_t now_ms) {
        now_ms_ = now_ms;
    }

    std::int64_t Keyspace::now_ms() const {
        return now_ms_;
    }

    bool Keyspace::del(const std::string& key) {
        remove_if_expired(key); // returns false if key already expired

        auto it = entries_.find(key);
        if (it != entries_.end()) { // remove key from both
            entries_.erase(it);
            expires_.erase(key);
            return true;
        }

        return false;
    }

    // valid until key is changed or removed
    const std::string* Keyspace::get(const std::string& key) {
        remove_if_expired(key);

        auto it = entries_.find(key);

        if (it != entries_.end()) {
            return &it->second.value;
        }

        return nullptr;
    }

    void Keyspace::set(const std::string& key, std::string value) {
        entries_[key].value = std::move(value);
        expires_.erase(key); // clear expiration
    }

    void Keyspace::update(const std::string& key, std::string value) {
        remove_if_expired(key);

        entries_[key].value = std::move(value);
    }

    bool Keyspace::expire_at(const std::string& key, std::int64_t when_ms) {
        remove_if_expired(key);

        auto it = entries_.find(key);

        if (it == entries_.end()) {
            return false;
        } else if (when_ms <= now_ms_) { // new time is now or in the past
            return del(key);
        }

        expires_[key] = when_ms; // store new expiration
        return true;
    }

    std::optional<std::int64_t> Keyspace::expires_at(const std::string& key) {
        remove_if_expired(key);

        auto it = expires_.find(key);

        if (it != expires_.end()) {
            return it->second;
        }

        return std::nullopt;
    }
}
