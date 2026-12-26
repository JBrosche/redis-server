#include "commands.h"
#include "resp_writer.h"
#include "keyspace.h"
#include <cctype>
#include <algorithm>
#include <vector>

namespace kv {

    namespace {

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

        void handle_get(const Command& cmd, const Keyspace& db, std::string& out) {
            if (cmd.size() != 2) {
                write_error(out, "ERR wrong number of arguments for 'get' command");
            } else {
                if(const std::string* res = db.get(cmd[1])) {
                    write_bulk_string(out, *res);
                } else {
                    write_null(out);
                }
            }
        }

        void handle_set(const Command& cmd, Keyspace& db, std::string& out) {
            if (cmd.size() < 3) {
                write_error(out, "ERR wrong number of arguments for 'set' command");
            } else if (cmd.size() > 3) {
                write_error(out, "ERR syntax error");
            } else {
                db.set(cmd[1], cmd[2]);
                write_simple_string(out, "OK");
            }
        }

        void handle_del(const Command& cmd, Keyspace& db, std::string& out) {
            if (cmd.size() < 2) {
                write_error(out, "ERR wrong number of arguments for 'del' command");
            } else {
                // count occurences
                std::int64_t count = 0;
                for (std::size_t i = 1; i < cmd.size(); ++i) {
                    if (db.del(cmd[i])) {
                        count++;
                    }
                }
                write_integer(out, count);
            }
        }

        void handle_exists(const Command& cmd, const Keyspace& db, std::string& out) { 
            if (cmd.size() < 2) {
                write_error(out, "ERR wrong number of arguments for 'exists' command");
            } else {
                // count occurrences
                std::int64_t count = 0;
                for (std::size_t i = 1; i < cmd.size(); ++i) {
                    if (db.get(cmd[i])) {
                        count++;
                    }
                }
                write_integer(out, count);
            }
        }

        void handle_mget(const Command& cmd, const Keyspace& db, std::string& out) {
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

        void handle_unknown_command(const Command& cmd, std::string& out) {
            std::string args = "";
            for (std::size_t i = 1; i < cmd.size() && args.size() < 128; ++i) {
                size_t room = 128 - args.size();
                args += "'";
                args += cmd[i].substr(0, room);
                args += "' ";
            }
            write_error(out, "ERR unknown command '" + cmd[0].substr(0, 128) + "', with args beginning with: " + args);
        }
    }

    void handle_command(const Command& cmd, Keyspace& db, std::string& out) {
        const auto& command_name = cmd[0];
        std::string upper_command_name = command_name;
        std::transform(upper_command_name.begin(), upper_command_name.end(), upper_command_name.begin(), 
                        [](unsigned char c) { return std::toupper(c); });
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
        } else {
            handle_unknown_command(cmd, out);
        }
    }
}
