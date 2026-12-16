// KERNIVEX - minimal JSON writer implementation.
#include "kernivex/core/json_writer.hpp"

#include <cmath>
#include <cstdio>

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

void JsonWriter::before_value() {
    if (after_key_) {
        after_key_ = false;
        return;
    }
    if (!first_in_container_.empty()) {
        if (!first_in_container_.back()) {
            out_ += ',';
        }
        first_in_container_.back() = false;
    }
}

JsonWriter& JsonWriter::begin_object() {
    before_value();
    out_ += '{';
    first_in_container_.push_back(true);
    return *this;
}

JsonWriter& JsonWriter::end_object() {
    if (!first_in_container_.empty()) {
        first_in_container_.pop_back();
    }
    out_ += '}';
    return *this;
}

JsonWriter& JsonWriter::begin_array() {
    before_value();
    out_ += '[';
    first_in_container_.push_back(true);
    return *this;
}

JsonWriter& JsonWriter::end_array() {
    if (!first_in_container_.empty()) {
        first_in_container_.pop_back();
    }
    out_ += ']';
    return *this;
}

JsonWriter& JsonWriter::key(std::string_view name) {
    before_value();
    out_ += '"';
    out_ += json_escape(name);
    out_ += "\":";
    after_key_ = true;
    return *this;
}

JsonWriter& JsonWriter::string_value(std::string_view text) {
    before_value();
    out_ += '"';
    out_ += json_escape(text);
    out_ += '"';
    return *this;
}

JsonWriter& JsonWriter::bool_value(bool value) {
    before_value();
    out_ += value ? "true" : "false";
    return *this;
}

JsonWriter& JsonWriter::int_value(std::int64_t value) {
    before_value();
    out_ += std::to_string(value);
    return *this;
}

JsonWriter& JsonWriter::uint_value(std::uint64_t value) {
    before_value();
    out_ += std::to_string(value);
    return *this;
}

JsonWriter& JsonWriter::double_value(double value) {
    if (!std::isfinite(value)) {
        return null_value();
    }
    before_value();
    char buffer[64];
    const int length = std::snprintf(buffer, sizeof(buffer), "%.3f", value);
    if (length > 0 && static_cast<std::size_t>(length) < sizeof(buffer)) {
        out_.append(buffer, static_cast<std::size_t>(length));
    } else {
        out_ += "null";
    }
    return *this;
}

JsonWriter& JsonWriter::null_value() {
    before_value();
    out_ += "null";
    return *this;
}

}  // namespace kernivex::core
