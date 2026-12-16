// KERNIVEX - command-line parser implementation (M01, extended in M02).
#include "kernivex/core/cli.hpp"

#include <charconv>
#include <system_error>

namespace kernivex::core {

namespace {

const OptionSpec* find_option(std::span<const OptionSpec> options, std::string_view name) {
    for (const OptionSpec& spec : options) {
        if (spec.name == name || (!spec.alias.empty() && spec.alias == name)) {
            return &spec;
        }
    }
    return nullptr;
}

const PlannedOption* find_planned(std::span<const PlannedOption> planned, std::string_view name) {
    for (const PlannedOption& option : planned) {
        if (option.name == name) {
            return &option;
        }
    }
    return nullptr;
}

bool looks_like_negative_number(std::string_view text) {
    return text.size() >= 2 && text[0] == '-' && text[1] >= '0' && text[1] <= '9';
}

CliParseResult fail(CliErrorKind kind, std::string message) {
    CliParseResult result;
    result.error = kind;
    result.message = std::move(message);
    return result;
}

}  // namespace

const char* to_string(CliErrorKind kind) noexcept {
    switch (kind) {
        case CliErrorKind::None: return "none";
        case CliErrorKind::UnknownOption: return "unknown_option";
        case CliErrorKind::NotImplementedYet: return "not_implemented_yet";
        case CliErrorKind::UnexpectedValue: return "unexpected_value";
        case CliErrorKind::MissingValue: return "missing_value";
        case CliErrorKind::InvalidNumber: return "invalid_number";
        case CliErrorKind::OutOfRange: return "out_of_range";
        case CliErrorKind::IntegerOverflow: return "integer_overflow";
        case CliErrorKind::DuplicateOption: return "duplicate_option";
        case CliErrorKind::ConflictingOptions: return "conflicting_options";
    }
    return "unknown";
}

bool CliParseResult::has(std::string_view name) const {
    const std::string key(name);
    return flags.count(key) != 0 || strings.count(key) != 0 || integers.count(key) != 0;
}

std::optional<std::string> CliParseResult::string_value(std::string_view name) const {
    const auto found = strings.find(std::string(name));
    if (found == strings.end()) {
        return std::nullopt;
    }
    return found->second;
}

std::optional<std::int64_t> CliParseResult::integer_value(std::string_view name) const {
    const auto found = integers.find(std::string(name));
    if (found == integers.end()) {
        return std::nullopt;
    }
    return found->second;
}

IntegerParseStatus parse_decimal_int64(std::string_view text, std::int64_t& value) noexcept {
    if (text.empty()) {
        return IntegerParseStatus::Invalid;
    }
    // Only an optional '-' followed by digits (std::from_chars also rejects '+'
    // and spaces, but check explicitly so the rule is obvious).
    const std::size_t first_digit = (text[0] == '-') ? 1 : 0;
    if (first_digit == text.size()) {
        return IntegerParseStatus::Invalid;
    }
    for (std::size_t index = first_digit; index < text.size(); ++index) {
        if (text[index] < '0' || text[index] > '9') {
            return IntegerParseStatus::Invalid;
        }
    }
    std::int64_t parsed = 0;
    const char* const begin = text.data();
    const char* const end = text.data() + text.size();
    const std::from_chars_result outcome = std::from_chars(begin, end, parsed, 10);
    if (outcome.ec == std::errc::result_out_of_range) {
        return IntegerParseStatus::Overflow;
    }
    if (outcome.ec != std::errc() || outcome.ptr != end) {
        return IntegerParseStatus::Invalid;
    }
    value = parsed;
    return IntegerParseStatus::Ok;
}

CliParseResult parse_command_line(std::span<const std::string> arguments,
                                  std::span<const OptionSpec> options,
                                  std::span<const PlannedOption> planned,
                                  std::span<const OptionConflict> conflicts) {
    CliParseResult result;

    for (std::size_t index = 0; index < arguments.size(); ++index) {
        const std::string& argument = arguments[index];
        const std::string_view text(argument);

        if (text.empty() || text.front() != '-') {
            return fail(CliErrorKind::UnexpectedValue,
                        "unexpected argument '" + argument +
                            "' (positional arguments are not accepted; options start with --)");
        }

        // Split "--name=value".
        const std::size_t equals = text.find('=');
        const std::string_view name = text.substr(0, equals);
        const bool has_inline_value = equals != std::string_view::npos;
        const std::string_view inline_value =
            has_inline_value ? text.substr(equals + 1) : std::string_view{};

        const OptionSpec* spec = find_option(options, name);
        if (spec == nullptr) {
            if (const PlannedOption* option = find_planned(planned, name)) {
                return fail(CliErrorKind::NotImplementedYet,
                            "option '" + std::string(option->name) +
                                "' is part of the planned interface but is not implemented yet "
                                "(planned for milestone " +
                                std::string(option->milestone) + ")");
            }
            return fail(CliErrorKind::UnknownOption, "unknown option '" + std::string(name) + "'");
        }

        const std::string canonical(spec->name);
        if (result.has(canonical)) {
            return fail(CliErrorKind::DuplicateOption,
                        "option '" + canonical + "' was given more than once");
        }

        if (spec->kind == OptionKind::Flag) {
            if (has_inline_value) {
                return fail(CliErrorKind::UnexpectedValue,
                            "option '" + canonical + "' does not take a value");
            }
            result.flags.insert(canonical);
            continue;
        }

        // Value-taking option: find the value.
        std::string_view value;
        if (has_inline_value) {
            value = inline_value;
        } else if (index + 1 < arguments.size()) {
            const std::string_view next(arguments[index + 1]);
            const bool next_is_option =
                next.rfind("--", 0) == 0 || (!next.empty() && next[0] == '-' && !looks_like_negative_number(next));
            if (!next_is_option) {
                value = next;
                ++index;
            }
        }
        if (value.empty()) {
            return fail(CliErrorKind::MissingValue, "option '" + canonical + "' needs a value");
        }

        if (spec->kind == OptionKind::String) {
            result.strings.emplace(canonical, std::string(value));
            continue;
        }

        std::int64_t number = 0;
        const IntegerParseStatus status = parse_decimal_int64(value, number);
        if (status == IntegerParseStatus::Overflow) {
            return fail(CliErrorKind::IntegerOverflow,
                        "value '" + std::string(value) + "' for option '" + canonical +
                            "' does not fit in a 64-bit integer");
        }
        if (status != IntegerParseStatus::Ok) {
            return fail(CliErrorKind::InvalidNumber,
                        "value '" + std::string(value) + "' for option '" + canonical +
                            "' is not a whole decimal number");
        }
        if (number < spec->min_value || number > spec->max_value) {
            return fail(CliErrorKind::OutOfRange,
                        "value " + std::to_string(number) + " for option '" + canonical +
                            "' is outside the allowed range " + std::to_string(spec->min_value) +
                            ".." + std::to_string(spec->max_value));
        }
        result.integers.emplace(canonical, number);
    }

    for (const OptionConflict& conflict : conflicts) {
        if (result.has(conflict.first) && result.has(conflict.second)) {
            return fail(CliErrorKind::ConflictingOptions,
                        "options '" + std::string(conflict.first) + "' and '" +
                            std::string(conflict.second) + "' cannot be used together");
        }
    }
    return result;
}

CliParseResult parse_flags(std::span<const std::string> arguments,
                           std::span<const FlagSpec> supported,
                           std::span<const PlannedOption> planned) {
    std::vector<OptionSpec> options;
    options.reserve(supported.size());
    for (const FlagSpec& flag : supported) {
        OptionSpec spec;
        spec.name = flag.name;
        spec.alias = flag.alias;
        spec.kind = OptionKind::Flag;
        options.push_back(spec);
    }
    return parse_command_line(arguments, options, planned);
}

}  // namespace kernivex::core
