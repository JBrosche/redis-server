#include "resp_parser.h"
#include <charconv>
#include <climits>

namespace {
    kv::Command split(std::string_view line) {
        kv::Command words;
        std::size_t start = 0;
        while (start < line.size()) {
            std::size_t end = line.find(' ', start);
            if (end == std::string_view::npos) {
                words.emplace_back(line.substr(start));
                break;
            }
            else {
                if (end > start) {
                    words.emplace_back(line.substr(start, end - start));
                }
                start = end + 1;
            }
        }
        return words;
    }
}

namespace kv {
    void RespParser::feed(std::string_view data) {
        buffer_ += data;
    }

    ParseResult RespParser::next() {
        while(true) {
            if (elements_left_ == 0) {
                std::size_t pos = buffer_.find("\r\n", parse_index_);
                if (pos == std::string::npos) { // Need more bytes
                    if (buffer_.size() - parse_index_ > 64 * 1024) {
                        if (buffer_[parse_index_] == '*') {
                            return ParseError{"Protocol error: too big mbulk count string"};
                        }
                        return ParseError{"Protocol error: too big inline request"};
                    }
                    return std::monostate{}; // Need more bytes
                }
                if (buffer_[parse_index_] == '*') { // Multibulk request
                    long long count = 0;
                    auto [ptr, ec] = std::from_chars(buffer_.data() + parse_index_ + 1, buffer_.data() + pos, count);
                    if (ec != std::errc{} || (ptr != buffer_.data() + pos)){ // Invalid length
                        return ParseError{"Protocol error: invalid multibulk length"};
                    }
                    if (count > INT_MAX) {
                        return ParseError{"Protocol error: invalid multibulk length"};
                    }
                    parse_index_ = pos + 2;
                    if (count <= 0) {
                        continue;
                    }
                    elements_left_ = static_cast<std::size_t>(count);
                }
                else { // Inline request
                    kv::Command words = split(buffer_.substr(parse_index_, pos - parse_index_));
                    parse_index_ = pos + 2;
                    if (words.empty()) { // empty line
                        continue;
                    }
                    if (parse_index_ == buffer_.size()) {
                    buffer_.clear();
                    parse_index_ = 0;
                }
                    return words;
                }
            }
            else if (elements_left_ > 0) { // IMPLEMENT PART B AND C
                while (elements_left_ > 0) {
                    if (!bulk_length_.has_value()) {
                        std::size_t pos = buffer_.find("\r\n", parse_index_);
                        if (pos == std::string::npos) { // Need more bytes
                            if (buffer_.size() - parse_index_ > 64 * 1024) {
                                return ParseError{"Protocol error: too big bulk count string"};
                            }
                            return std::monostate{};
                        }
                        if (buffer_[parse_index_] != '$') { // Invalid Bulk Length
                            return ParseError{std::string("Protocol error: expected '$', got '") + buffer_[parse_index_] + "'"};
                        }
                        long long length = 0;
                        auto [ptr, ec] = std::from_chars(buffer_.data() + parse_index_ + 1, buffer_.data() + pos, length);
                        if (ec != std::errc{} || (ptr != buffer_.data() + pos)){ // Invalid length
                            return ParseError{"Protocol error: invalid bulk length"};
                        }
                        if (length < 0 || length > 512LL * 1024 * 1024) {
                            return ParseError{"Protocol error: invalid bulk length"};
                        }
                        bulk_length_ = static_cast<std::size_t>(length);
                        parse_index_ = pos + 2;
                    }
                    if (bulk_length_.value() + 2 > buffer_.size() - parse_index_) { // Need more bytes
                        return std::monostate{};
                    }
                    parsed_data_.emplace_back(buffer_.substr(parse_index_, bulk_length_.value()));
                    parse_index_ += bulk_length_.value() + 2; // Skip the bulk and "\r\n"
                    bulk_length_ = std:: nullopt;
                    elements_left_ -= 1;
                }
                if (parse_index_ == buffer_.size()) {
                    buffer_.clear();
                    parse_index_ = 0;
                }
                Command res = std::move(parsed_data_);
                parsed_data_.clear();
                return res;
            }
        }
    }
}