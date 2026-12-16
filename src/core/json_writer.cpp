// KERNIVEX - JSON writer implementation (M01, hardened in M02).
#include "kernivex/core/json_writer.hpp"

#include <charconv>
#include <cmath>
#include <system_error>

namespace kernivex::core {

std::string json_escape(std::string_view text) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string escaped;
    escaped.reserve(text.size() + 8);
    for (const char raw : text) {
        const auto byte = static_cast<unsigned char>(raw);
        switch (raw) {
            case '"': escaped += "\\\""; break;
            case '\\': escaped += "\\\\"; break;
            case '\b': escaped += "\\b"; break;
            case '\f': escaped += "\\f"; break;
            case '\n': escaped += "\\n"; break;
            case '\r': escaped += "\\r"; break;
            case '\t': escaped += "\\t"; break;
            default:
                if (byte < 0x20) {
                    escaped += "\\u00";
                    escaped += kHex[(byte >> 4) & 0x0F];
                    escaped += kHex[byte & 0x0F];
                } else {
                    escaped += raw;  // UTF-8 bytes above 0x7F pass through unchanged
                }
                break;
        }
    }
    return escaped;
}

bool JsonWriter::fail(const char* message) {
    if (error_.empty()) {
        error_ = message;
    }
    return false;
}

bool JsonWriter::complete() const noexcept {
    return error_.empty() && stack_.empty() && top_level_written_ && !after_key_;
}

bool JsonWriter::before_value(const char* what) {
    if (!error_.empty()) {
        return false;  // already failed: ignore everything
    }
    if (stack_.empty()) {
        if (top_level_written_) {
            return fail("a second top-level value was written; a document holds exactly one");
        }
        top_level_written_ = true;
        return true;
    }
    Frame& frame = stack_.back();
    if (frame.type == Container::Object) {
        if (!after_key_) {
            return fail(what);
        }
        after_key_ = false;  // the key already wrote any comma
        return true;
    }
    // Array element.
    if (!frame.first) {
        out_ += ',';
    }
    frame.first = false;
    return true;
}

JsonWriter& JsonWriter::begin_object() {
    if (before_value("an object inside an object must follow key()")) {
        out_ += '{';
        stack_.push_back({Container::Object, true});
    }
    return *this;
}

JsonWriter& JsonWriter::end_object() {
    if (!error_.empty()) {
        return *this;
    }
    if (stack_.empty() || stack_.back().type != Container::Object) {
        fail("end_object() does not match an open object");
        return *this;
    }
    if (after_key_) {
        fail("end_object() called after key() without a value");
        return *this;
    }
    stack_.pop_back();
    out_ += '}';
    return *this;
}

JsonWriter& JsonWriter::begin_array() {
    if (before_value("an array inside an object must follow key()")) {
        out_ += '[';
        stack_.push_back({Container::Array, true});
    }
    return *this;
}

JsonWriter& JsonWriter::end_array() {
    if (!error_.empty()) {
        return *this;
    }
    if (stack_.empty() || stack_.back().type != Container::Array) {
        fail("end_array() does not match an open array");
        return *this;
    }
    stack_.pop_back();
    out_ += ']';
    return *this;
}

JsonWriter& JsonWriter::key(std::string_view name) {
    if (!error_.empty()) {
        return *this;
    }
    if (stack_.empty() || stack_.back().type != Container::Object) {
        fail("key() used outside an object");
        return *this;
    }
    if (after_key_) {
        fail("key() called twice without a value in between");
        return *this;
    }
    Frame& frame = stack_.back();
    if (!frame.first) {
        out_ += ',';
    }
    frame.first = false;
    out_ += '"';
    out_ += json_escape(name);
    out_ += "\":";
    after_key_ = true;
    return *this;
}

JsonWriter& JsonWriter::string_value(std::string_view text) {
    if (before_value("a value inside an object must follow key()")) {
        out_ += '"';
        out_ += json_escape(text);
        out_ += '"';
    }
    return *this;
}

JsonWriter& JsonWriter::bool_value(bool value) {
    if (before_value("a value inside an object must follow key()")) {
        out_ += value ? "true" : "false";
    }
    return *this;
}

JsonWriter& JsonWriter::int_value(std::int64_t value) {
    if (before_value("a value inside an object must follow key()")) {
        char buffer[32];
        const std::to_chars_result outcome = std::to_chars(buffer, buffer + sizeof(buffer), value);
        out_.append(buffer, outcome.ptr);
    }
    return *this;
}

JsonWriter& JsonWriter::uint_value(std::uint64_t value) {
    if (before_value("a value inside an object must follow key()")) {
        char buffer[32];
        const std::to_chars_result outcome = std::to_chars(buffer, buffer + sizeof(buffer), value);
        out_.append(buffer, outcome.ptr);
    }
    return *this;
}

JsonWriter& JsonWriter::double_value(double value) {
    if (!std::isfinite(value)) {
        return null_value();
    }
    if (before_value("a value inside an object must follow key()")) {
        char buffer[384];  // enough for any double in fixed notation with 3 decimals
        const std::to_chars_result outcome =
            std::to_chars(buffer, buffer + sizeof(buffer), value, std::chars_format::fixed, 3);
        if (outcome.ec == std::errc()) {
            out_.append(buffer, outcome.ptr);
        } else {
            out_ += "null";
        }
    }
    return *this;
}

JsonWriter& JsonWriter::null_value() {
    if (before_value("a value inside an object must follow key()")) {
        out_ += "null";
    }
    return *this;
}

}  // namespace kernivex::core
