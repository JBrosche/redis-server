#include "commands.h"
#include "resp_writer.h"
#include "keyspace.h"
#include <cctype>
#include <algorithm>
#include <cstdint>
#include <optional>
#include <charconv>

namespace kv {

    namespace {

        std::string to_upper(std::string s) {
            std::transform(s.begin(), s.end(), s.begin(), 
                        [](unsigned char c) { return std::toupper(c); });
            return s;
        }

        // parses s as Redis does with no spaces, leading zeroes, or '+'
        std::optional<std::int64_t> parse_int(const std::string& s) {
            std::int64_t number = 0;
            auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), number);

            if (ec == std::errc() && ptr == s.data() + s.size() && std::to_string(number) == s) {
                return number;
            }
            return std::nullopt;
        }

        void handle_ping(const Command& cmd, std::string& out) {
            if (cmd.size() == 1) {
                write_simple_string(out, "PONG");
            } else if (cmd.size() == 2) {
                write_bulk_string(out, cmd[1]);
            } else {
                write_error(out, "ERR wrong number of arguments for 'ping' command");
            }
        }

        void handle_echo(const Command& cmd, std::string& out) {
            if (cmd.size() != 2) {
                write_error(out, "ERR wrong number of arguments for 'echo' command");
            } else {
                write_bulk_string(out, cmd[1]);
            }
        }

        void handle_get(const Command& cmd, Keyspace& db, std::string& out) {
            if (cmd.size() != 2) {
                write_error(out, "ERR wrong number of arguments for 'get' command");
            } else {
                if(const std::string* res = db.get(cmd[1])) {
                    write_bulk_string(out, *res);
                } else if (db.find(cmd[1])) {
                    write_error(out, "WRONGTYPE Operation against a key holding the wrong kind of value");
                } else {
                    write_null(out);
                }
            }
        }

        void handle_set(const Command& cmd, Keyspace& db, std::string& out) {
            if (cmd.size() < 3) {
                write_error(out, "ERR wrong number of arguments for 'set' command");
                return;
            }

            bool nx = false, xx = false, get = false;
            std::string expiry_opt; // empty if none given
            std::string expiry_value; // text after EX, PX, EXAT, PXAT
            for (std::size_t i = 3; i < cmd.size(); ++i) {
                const std::string com = to_upper(cmd[i]);
                const bool takes_value = com == "EX" || com == "PX" || com == "EXAT" || com == "PXAT";
                const bool no_conflict = expiry_opt.empty() || expiry_opt == com;
                if (com == "NX" && !xx) {
                    nx = true;
                } else if (com == "XX" && !nx) {
                    xx = true;
                } else if (com == "GET") {
                    get = true;
                } else if(takes_value && no_conflict && i + 1 < cmd.size()) {
                    expiry_opt = com;
                    expiry_value = cmd[i + 1];
                    i++;
                } else if (com == "KEEPTTL" && no_conflict) {
                    expiry_opt = com;
                } else {
                    write_error(out, "ERR syntax error");
                    return;
                }
            }
            
            std::optional<std::int64_t> deadline; // empty if no EX, PX, EXAT, PXAT
            if(!expiry_opt.empty() && expiry_opt != "KEEPTTL") {
                auto parsed = parse_int(expiry_value);
                if (!parsed) {
                    write_error(out, "ERR value is not an integer or out of range");
                    return;
                } 

                std::int64_t when = *parsed;
                if (when <= 0) {
                    write_error(out, "ERR invalid expire time in 'set' command");
                    return;
                }
                
                if (expiry_opt == "EX" || expiry_opt == "EXAT") {
                    if (when > INT64_MAX / 1000) {
                        write_error(out, "ERR invalid expire time in 'set' command");
                        return;
                    }
                    when *= 1000;
                }

                if (expiry_opt == "EX" || expiry_opt == "PX") {
                    if (when > INT64_MAX - db.now_ms()) {
                        write_error(out, "ERR invalid expire time in 'set' command");
                        return;
                    }
                    when += db.now_ms();
                }

                deadline = when;
            }

            const std::string* old = db.get(cmd[1]);
            const bool exists = db.find(cmd[1]) != nullptr;

            if (get && exists && !old) {
                write_error(out, "WRONGTYPE Operation against a key holding the wrong kind of value");
                return;
            }

            // Run before db.set
            if (get) {
                if (old) {
                    write_bulk_string(out, *old);
                } else {
                    write_null(out);
                }
            }

            if ((nx && exists) || (xx && !exists)) {
                if (!get) {
                    write_null(out);
                }
                return;
            }

            if (expiry_opt == "KEEPTTL") {
                db.update(cmd[1], cmd[2]);
            } else if (deadline) {
                db.set(cmd[1], cmd[2]);
                db.expire_at(cmd[1], *deadline);
            } else {
                db.set(cmd[1], cmd[2]);
            }

            if (!get) {
                write_simple_string(out, "OK");
            }
        }

        void handle_del(const Command& cmd, Keyspace& db, std::string& out) {
            if (cmd.size() < 2) {
                write_error(out, "ERR wrong number of arguments for 'del' command");
            } else {
                // count occurrences
                std::int64_t count = 0;
                for (std::size_t i = 1; i < cmd.size(); ++i) {
                    if (db.del(cmd[i])) {
                        count++;
                    }
                }
                write_integer(out, count);
            }
        }

        void handle_exists(const Command& cmd, Keyspace& db, std::string& out) { 
            if (cmd.size() < 2) {
                write_error(out, "ERR wrong number of arguments for 'exists' command");
            } else {
                // count occurrences
                std::int64_t count = 0;
                for (std::size_t i = 1; i < cmd.size(); ++i) {
                    if (db.find(cmd[i])) {
                        count++;
                    }
                }
                write_integer(out, count);
            }
        }

        void handle_mget(const Command& cmd, Keyspace& db, std::string& out) {
            if (cmd.size() < 2) {
                write_error(out, "ERR wrong number of arguments for 'mget' command");
            } else {
                write_array_header(out, cmd.size() - 1);
                for (std::size_t i = 1; i < cmd.size(); ++i) {
                    if (const std::string* val = db.get(cmd[i])) {
                        write_bulk_string(out, *val);
                    } else {
                        write_null(out); // write null if val doesn't exist like Redis
                    }
                }
            }
        }

        void handle_mset(const Command& cmd, Keyspace& db, std::string& out) {
            if (cmd.size() < 3 || cmd.size() % 2 == 0) {
                write_error(out, "ERR wrong number of arguments for 'mset' command");
            } else {
                for (std::size_t i = 1; i < cmd.size() - 1; i += 2) {
                    db.set(cmd[i], cmd[i + 1]);
                }
                write_simple_string(out, "OK");
            }
        }

        // increment or decrement, delta is either -1 or 1
        void handle_incr_decr(const Command& cmd, Keyspace& db, std::string& out, std::int64_t delta) {
            if (cmd.size() != 2) {
                std::string lower_command_name = (delta > 0) ? "incr" : "decr";
                write_error(out, "ERR wrong number of arguments for '" + lower_command_name + "' command");
                return;
            }

            std::int64_t value = 0; // missing key is 0
            if (const std::string* res = db.get(cmd[1])) {
                auto parsed = parse_int(*res);
                if (!parsed) {
                    write_error(out, "ERR value is not an integer or out of range");
                    return;
                }
                value = *parsed;
            } else if (db.find(cmd[1])) {
                write_error(out, "WRONGTYPE Operation against a key holding the wrong kind of value");
                return;
            }

            // Check for overflow
            if ((delta > 0 && value > INT64_MAX - delta) ||
                (delta < 0 && value < INT64_MIN - delta)) {
                    write_error(out, "ERR increment or decrement would overflow");
                    return;
            }

            value += delta;
            db.update(cmd[1], std::to_string(value));
            write_integer(out, value);
        }

        void handle_ttl(const Command& cmd, Keyspace& db, std::string& out) {
            if (cmd.size() != 2) {
                write_error(out, "ERR wrong number of arguments for 'ttl' command");
                return;
            }
            if (!db.find(cmd[1])) { // key missing
                write_integer(out, -2);
                return;
            }
            auto deadline = db.expires_at(cmd[1]); 
            if (!deadline) { // no timeout
                write_integer(out, -1);
                return;
            }
            auto ttl = (*deadline - db.now_ms() + 500) / 1000;
            write_integer(out, ttl);
        }

        void handle_expire(const Command& cmd, Keyspace& db, std::string& out) {
             if (cmd.size() != 3) {
                write_error(out, "ERR wrong number of arguments for 'expire' command");
                return;
            }

            auto seconds = parse_int(cmd[2]);
            if (!seconds) {
                write_error(out, "ERR value is not an integer or out of range");
                return;
            }

            // check seconds to ms
            if (*seconds > INT64_MAX / 1000 || *seconds < INT64_MIN / 1000) {
                write_error(out, "ERR invalid expire time in 'expire' command");
                return;
            }
            const std::int64_t ms = *seconds * 1000;

            if (ms > INT64_MAX - db.now_ms()) {
                write_error(out, "ERR invalid expire time in 'expire' command");
                return;
            }
            const std::int64_t deadline = ms + db.now_ms();

            write_integer(out, db.expire_at(cmd[1], deadline) ? 1 : 0);
        }

        void handle_push(const Command& cmd, Keyspace& db, std::string& out, bool front) {
            if (cmd.size() < 3) {
                std::string lower_command_name = (front) ? "lpush" : "rpush";
                write_error(out, "ERR wrong number of arguments for '" + lower_command_name + "' command");
                return;
            }

            Keyspace::Value* value = db.find(cmd[1]);

            if (!value) {
                db.set(cmd[1], std::deque<std::string>{});
                value = db.find(cmd[1]);
            }

            auto list = std::get_if<std::deque<std::string>>(value);
            if (!list) {
                write_error(out, "WRONGTYPE Operation against a key holding the wrong kind of value");
                return;
            }

            if (front) {
                for (std::size_t i = 2; i < cmd.size(); ++i) {
                    list->push_front(cmd[i]);
                }
            } else {
                for (std::size_t i = 2; i < cmd.size(); ++i) {
                    list->push_back(cmd[i]);
                }
            }

            write_integer(out, list->size());
        }

        void handle_llen(const Command& cmd, Keyspace& db, std::string& out) {
            if (cmd.size() != 2) {
                write_error(out, "ERR wrong number of arguments for 'llen' command");
                return;
            }

            Keyspace::Value* value = db.find(cmd[1]);
            if (!value) {
                write_integer(out, 0);
                return;
            }

            auto list = std::get_if<std::deque<std::string>>(value);
            if (!list) {
                write_error(out, "WRONGTYPE Operation against a key holding the wrong kind of value");
                return;
            }

            write_integer(out, list->size());
        }

        void handle_lrange(const Command& cmd, Keyspace& db, std::string& out) {
            if (cmd.size() != 4) {
                write_error(out, "ERR wrong number of arguments for 'lrange' command");
                return;
            }

            auto start = parse_int(cmd[2]);
            if (!start) {
                write_error(out, "ERR value is not an integer or out of range");
                return;
            }
            auto end = parse_int(cmd[3]);
            if (!end) {
                write_error(out, "ERR value is not an integer or out of range");
                return;
            }

            Keyspace::Value* value = db.find(cmd[1]);
            if (!value) {
                write_array_header(out, 0);
                return;
            }

            auto list = std::get_if<std::deque<std::string>>(value);
            if (!list) {
                write_error(out, "WRONGTYPE Operation against a key holding the wrong kind of value");
                return;
            }

            const std::int64_t size = list->size();
            std::int64_t first = *start;
            std::int64_t last = *end;

            if (first < 0) {
                first += size;
            }
            if (last < 0) {
                last += size;
            }
            if (first < 0) {
                first = 0;
            }
            if (first > last || first >= size) {
                write_array_header(out, 0);
                return;
            }
            if (last >= size) {
                last = size - 1;
            }

            write_array_header(out, last - first + 1);
            for (int64_t i = first; i <= last; ++i) {
                write_bulk_string(out, (*list)[i]);
            }
        }

        void handle_pop(const Command& cmd, Keyspace& db, std::string& out, bool front) {
            if (cmd.size() != 2 && cmd.size() != 3) {
                std::string lower_command_name = (front) ? "lpop" : "rpop";
                write_error(out, "ERR wrong number of arguments for '" + lower_command_name + "' command");
                return;
            }

            const bool has_count = cmd.size() == 3;
            std::int64_t count = 1;
            if (has_count) {
                auto parsed = parse_int(cmd[2]);
                if (!parsed || *parsed < 0) {
                    write_error(out, "ERR value is out of range, must be positive");
                    return;
                }
                count = *parsed;
            }

            Keyspace::Value* value = db.find(cmd[1]);
            if (!value) {
                if (has_count) {
                    write_null_array(out);
                } else {
                    write_null(out);
                }
                return;
            }

            auto list = std::get_if<std::deque<std::string>>(value);
            if (!list) {
                write_error(out, "WRONGTYPE Operation against a key holding the wrong kind of value");
                return;
            }

            const std::int64_t size = list->size();
            if (count >= size) {
                count = size;
            }

            if (has_count) {
                write_array_header(out, count);
            }

            if (front) {
                for (std::int64_t i = 0; i < count; ++i) {
                    write_bulk_string(out, list->front());
                    list->pop_front();
                }
            } else {
                for (std::int64_t i = 0; i < count; ++i) {
                    write_bulk_string(out, list->back());
                    list->pop_back();
                }
            }

            if (list->empty()) {
                db.del(cmd[1]);
            }
        }

        void handle_hset(const Command& cmd, Keyspace& db, std::string& out) {
            if (cmd.size() < 4 || cmd.size() % 2 == 1) {
                write_error(out, "ERR wrong number of arguments for 'hset' command");
                return;
            }

            Keyspace::Value* value = db.find(cmd[1]);
            if (!value) {
                db.set(cmd[1], std::unordered_map<std::string, std::string>{});
                value = db.find(cmd[1]);
            }

            auto hash = std::get_if<std::unordered_map<std::string, std::string>>(value);
            if (!hash) {
                write_error(out, "WRONGTYPE Operation against a key holding the wrong kind of value");
                return;
            }

            std::int64_t added = 0;
            for (std::size_t i = 2; i < cmd.size(); i += 2) {
                auto result = hash->insert_or_assign(cmd[i], cmd[i + 1]);
                if (result.second) {
                    ++added;
                }
            }

            write_integer(out, added);
        }

        void handle_hget(const Command& cmd, Keyspace& db, std::string& out) {
            if (cmd.size() != 3) {
                write_error(out, "ERR wrong number of arguments for 'hget' command");
                return;
            }

            Keyspace::Value* value = db.find(cmd[1]);
            if (!value) {
                write_null(out);
                return;
            }

            auto hash = std::get_if<std::unordered_map<std::string, std::string>>(value);
            if (!hash) {
                write_error(out, "WRONGTYPE Operation against a key holding the wrong kind of value");
                return;
            }

            auto it = hash->find(cmd[2]);
            if (it == hash->end()) {
                write_null(out);
                return;
            }
            write_bulk_string(out, it->second);
        }

        void handle_hdel(const Command& cmd, Keyspace& db, std::string& out) {
            if (cmd.size() < 3) {
                write_error(out, "ERR wrong number of arguments for 'hdel' command");
                return;
            }

            Keyspace::Value* value = db.find(cmd[1]);
            if (!value) {
                write_integer(out, 0);
                return;
            }

            auto hash = std::get_if<std::unordered_map<std::string, std::string>>(value);
            if (!hash) {
                write_error(out, "WRONGTYPE Operation against a key holding the wrong kind of value");
                return;
            }

            std::int64_t count = 0;
            for (std::size_t i = 2; i < cmd.size(); ++i) {
                count += hash->erase(cmd[i]);
            }

            if (hash->empty()) {
                db.del(cmd[1]);
            }

            write_integer(out, count);
        }

        void handle_hgetall(const Command& cmd, Keyspace& db, std::string& out) {
            if (cmd.size() != 2) {
                write_error(out, "ERR wrong number of arguments for 'hgetall' command");
                return;
            }

            Keyspace::Value* value = db.find(cmd[1]);
            if (!value) {
                write_array_header(out, 0);
                return;
            }

            auto hash = std::get_if<std::unordered_map<std::string, std::string>>(value);
            if (!hash) {
                write_error(out, "WRONGTYPE Operation against a key holding the wrong kind of value");
                return;
            }

            std::size_t count = hash->size() * 2;
            write_array_header(out, count);
            for (const auto& [field, val] : *hash) {
                write_bulk_string(out, field);
                write_bulk_string(out, val);
            }
        }

        void handle_unknown_command(const Command& cmd, std::string& out) {
            std::string args = "";     
            for (std::size_t i = 1; i < cmd.size() && args.size() < 128; ++i) {
                size_t room = 128 - args.size();
                args += "'";
                std::size_t zero_byte = cmd[i].find('\0');
                args += cmd[i].substr(0, std::min(room, zero_byte));
                args += "' ";
            }
            const std::size_t name_end = std::min<std::size_t>(128, cmd[0].find('\0'));
            std::string message = "ERR unknown command '" + cmd[0].substr(0, name_end) + "'";
            if (cmd.size() > 1) {
                message += ", with args beginning with: " + args;
            }
            write_error(out, message);
        }
    }

    void handle_command(const Command& cmd, Keyspace& db, std::string& out) {
        const std::string upper_command_name = to_upper(cmd[0]);
        if (upper_command_name == "PING") {
            handle_ping(cmd, out);
        } else if (upper_command_name == "ECHO") {
            handle_echo(cmd, out);
        } else if (upper_command_name == "GET") {
            handle_get(cmd, db, out);
        } else if (upper_command_name == "SET") {
            handle_set(cmd, db, out);
        } else if (upper_command_name == "DEL") {
            handle_del(cmd, db, out);
        } else if (upper_command_name == "EXISTS") {
            handle_exists(cmd, db, out);
        } else if (upper_command_name == "MSET") {
            handle_mset(cmd, db, out);
        } else if (upper_command_name == "MGET") {
            handle_mget(cmd, db, out);
        } else if (upper_command_name == "INCR") {
            handle_incr_decr(cmd, db, out, 1);
        } else if (upper_command_name == "DECR") {
            handle_incr_decr(cmd, db, out, -1);
        } else if (upper_command_name == "TTL") {
            handle_ttl(cmd, db, out);
        } else if (upper_command_name == "EXPIRE") {
            handle_expire(cmd,db, out);
        } else if (upper_command_name == "LPUSH") {
            handle_push(cmd, db, out, true);
        } else if (upper_command_name == "RPUSH") {
            handle_push(cmd, db, out, false);
        } else if (upper_command_name == "LLEN") {
            handle_llen(cmd, db, out);  
        } else if (upper_command_name == "LRANGE") {
            handle_lrange(cmd, db, out);
        } else if (upper_command_name == "LPOP") {
            handle_pop(cmd, db, out, true);
        } else if (upper_command_name == "RPOP") {
            handle_pop(cmd, db, out, false);
        } else if (upper_command_name == "HSET") {
            handle_hset(cmd, db, out);
        } else if (upper_command_name == "HGET") {
            handle_hget(cmd, db, out);
        } else if (upper_command_name == "HDEL") {
            handle_hdel(cmd, db, out);
        } else if (upper_command_name == "HGETALL") {
            handle_hgetall(cmd, db, out);
        } else {
            handle_unknown_command(cmd, out);
        }
    }
}
