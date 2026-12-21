#include "commands.h"
#include "resp_writer.h"
#include <cctype>
#include <algorithm>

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

    void handle_command(const Command& cmd, std::string& out) {
        const auto& command_name = cmd[0];
        std::string upper_command_name = command_name;
        std::transform(upper_command_name.begin(), upper_command_name.end(), upper_command_name.begin(), 
                        [](unsigned char c) { return std::toupper(c); });
        if (upper_command_name == "PING") {
            handle_ping(cmd, out);
        } else if (upper_command_name == "ECHO") {
            handle_echo(cmd, out);
        } else {
            handle_unknown_command(cmd, out);
        }
    }
}
