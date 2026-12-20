#include "resp_parser.h"
#include <charconv>
#include <climits>

namespace {
    kv::Command split(std::string_view line) {
        kv::Command words;
        std::size_t start = 0;
        while (start < line.size()) {
            std::size_t end = line.find_first_of(" \t", start);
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
                if (parse_index_ == buffer_.size()) { // Nothing to look at yet
                    return std::monostate{};
                }

                if (buffer_[parse_index_] == '*') { // Multibulk request
                    std::size_t pos = buffer_.find("\r\n", parse_index_);
                    if (pos == std::string::npos) { // Need more bytes
                        if (buffer_.size() - parse_index_ > 64 * 1024) { 
                            return ParseError{"Protocol error: too big mbulk count string"};
                        }
                        return std::monostate{};
                    }
                    long long count = 0;
                    auto [ptr, ec] = std::from_chars(buffer_.data() + parse_index_ + 1, buffer_.data() + pos, count);
                    if (ec != std::errc{} || ptr != buffer_.data() + pos || count > INT_MAX) { // Invalid count
                        return ParseError{"Protocol error: invalid multibulk length"};
                    }
                    parse_index_ = pos + 2;
                    if (count <= 0) { // *0 and *-1 are ignored, like Redis
                        continue;
                    }
                    elements_left_ = static_cast<std::size_t>(count);
                }
                else { // Inline request: ends in "\r\n" or just "\n"
                    std::size_t pos = buffer_.find('\n', parse_index_);
                    if (pos == std::string::npos) { // Need more bytes
                        if (buffer_.size() - parse_index_ > 64 * 1024) {
                            return ParseError{"Protocol error: too big inline request"};
                        }
                        return std::monostate{};
                    }
                    std::size_t line_end = pos;
                    if (line_end > parse_index_ && buffer_[line_end - 1] == '\r') { // Handle line end
                        line_end -= 1; // drop the '\r' of "\r\n"
                    }
                    Command words = split(std::string_view(buffer_).substr(parse_index_, line_end - parse_index_));
                    parse_index_ = pos + 1; // just past the '\n'
                    if (words.empty()) { // empty line is ignored
                        continue;
                    }
                    if (parse_index_ == buffer_.size()) { // used all bytes
                        buffer_.clear();
                        parse_index_ = 0;
                    }
                    return words;
                }
            }
            else if (elements_left_ > 0) { 
                while (elements_left_ > 0) {
                    if (!bulk_length_.has_value()) { // Parse bulk length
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