#pragma once
#include <string>
#include <string_view>
#include <vector>
#include <variant>
#include <cstddef>
#include <optional>

namespace kv {
    struct ParseError {
        std::string message;
    };

    using Command = std::vector<std::string>;
    using ParseResult = std::variant<std::monostate, Command, ParseError>;

    class RespParser {
        public:
            void feed(std::string_view data);

            [[nodiscard]] ParseResult next();

        private:
            std::string buffer_;
            Command parsed_data_;
            std::size_t parse_index_ = 0;
            std::size_t elements_left_ = 0;
            std::optional<std::size_t> bulk_length_ = std::nullopt;
    };
} // namespace kv

