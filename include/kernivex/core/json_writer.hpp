// KERNIVEX - minimal JSON writer (M01, hardened in M02).
//
// Builds ONE JSON document in a std::string and inserts commas for you:
//
//   JsonWriter json;
//   json.begin_object();
//   json.key("schema").string_value("kernivex.capabilities.v1");
//   json.key("ok").bool_value(true);
//   json.end_object();
//   json.complete()   -> true
//   json.str()        -> {"schema":"kernivex.capabilities.v1","ok":true}
//
// Rules enforced (M02). Breaking one is a programming error; the writer then
//   * records the FIRST error message (error()), sets ok() to false,
//   * ignores every later call, so str() never grows into invalid JSON,
//   * reports complete() == false.
// The rules:
//   - key() only directly inside an object, and only when no key is pending;
//   - inside an object every value must follow a key();
//   - end_object()/end_array() must match the innermost open container and
//     must not follow a key without its value;
//   - exactly one top-level value per writer.
// Numbers are formatted with std::to_chars, which never uses the C locale, so
// the decimal separator is always '.'. double_value() writes 3 decimal places
// (as in M01); NaN and infinity are written as null (M01 policy).
// The writer does not detect duplicate keys inside one object.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace kernivex::core {

// Escapes text for use inside a JSON string (quotes, backslashes, control characters).
std::string json_escape(std::string_view text);

class JsonWriter {
public:
    JsonWriter& begin_object();
    JsonWriter& end_object();
    JsonWriter& begin_array();
    JsonWriter& end_array();

    JsonWriter& key(std::string_view name);

    JsonWriter& string_value(std::string_view text);
    JsonWriter& bool_value(bool value);
    JsonWriter& int_value(std::int64_t value);
    JsonWriter& uint_value(std::uint64_t value);
    JsonWriter& double_value(double value);  // non-finite values are written as null
    JsonWriter& null_value();

    [[nodiscard]] const std::string& str() const noexcept { return out_; }

    // False after any rule violation.
    [[nodiscard]] bool ok() const noexcept { return error_.empty(); }
    // First rule violation, or empty.
    [[nodiscard]] const std::string& error() const noexcept { return error_; }
    // True when exactly one complete top-level value was written without errors
    // and every container is closed.
    [[nodiscard]] bool complete() const noexcept;
    // Current nesting depth (0 at top level).
    [[nodiscard]] std::size_t depth() const noexcept { return stack_.size(); }

private:
    enum class Container { Object, Array };
    struct Frame {
        Container type;
        bool first = true;
    };

    bool fail(const char* message);
    // Checks that a value may be written here and emits a comma if needed.
    bool before_value(const char* what);

    std::string out_;
    std::vector<Frame> stack_;
    bool after_key_ = false;
    bool top_level_written_ = false;
    std::string error_;
};

}  // namespace kernivex::core
