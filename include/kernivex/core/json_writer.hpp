// KERNIVEX - minimal JSON writer.
//
// Builds a JSON document in a std::string. The writer inserts commas for you:
//
//   JsonWriter json;
//   json.begin_object();
//   json.key("schema").string_value("kernivex.capabilities.v1");
//   json.key("ok").bool_value(true);
//   json.end_object();
//   // json.str() == {"schema":"kernivex.capabilities.v1","ok":true}
//
// Only what M01 needs is implemented. It does not parse JSON.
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

private:
    void before_value();

    std::string out_;
    std::vector<bool> first_in_container_;
    bool after_key_ = false;
};

}  // namespace kernivex::core
