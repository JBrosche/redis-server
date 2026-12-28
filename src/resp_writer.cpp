#include "resp_writer.h"

namespace kv {
    void write_simple_string(std::string& buffer, std::string_view str) {
        buffer += "+";
        buffer += str;
        buffer += "\r\n";
    }

    void write_error(std::string& buffer, std::string_view msg) {
        std::size_t pos = buffer.size() + 1;
        buffer += "-";
        buffer += msg;
        for (auto i = buffer.find_first_of("\r\n", pos); i != std::string::npos; i = buffer.find_first_of("\r\n", i + 1)) {
            buffer[i] = ' ';
        }
        buffer += "\r\n";
    }

    void write_integer(std::string& buffer, std::int64_t value) {
        buffer += ":";
        buffer += std::to_string(value);
        buffer += "\r\n";
    }

    void write_bulk_string(std::string& buffer, std::string_view str) {
        buffer += "$";
        buffer += std::to_string(str.size());
        buffer += "\r\n";
        buffer += str;
        buffer += "\r\n";
    }

    void write_null(std::string& buffer) {
        buffer += "$-1\r\n";
    }

    void write_array_header(std::string& buffer, std::size_t count) {
        buffer += "*";
        buffer += std::to_string(count);
        buffer += "\r\n";
    }

    void write_null_array(std::string& buffer) {
        buffer += "*-1\r\n";
    }
}
