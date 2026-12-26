#pragma once
#include "resp_parser.h"
#include "keyspace.h"
#include <string>

namespace kv {
    // Handles a command and appends to buffer, cmd must not be empty
    void handle_command(const Command& cmd, Keyspace& db, std::string& out);
}
