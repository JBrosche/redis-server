#pragma once
#include <string>
#include <string_view>
#include <cstdint>
#include <cstddef>

namespace kv {
    // str must not contain '\r' or '\n'
    void write_simple_string(std::string& buffer, std::string_view str);
    // msg includes the code but not the '-' or "\r\n"
    void write_error(std::string& buffer, std::string_view msg);
    void write_integer(std::string& buffer, std::int64_t value);
    void write_bulk_string(std::string& buffer, std::string_view str);
    void write_null(std::string& buffer);
    void write_array_header(std::string& buffer, std::size_t count);
    void write_null_array(std::string& buffer);
}
