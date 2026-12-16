// KERNIVEX - command-line parser (M01, extended in M02).
//
// The parser never ignores anything it does not understand.
//
// Option kinds (M02):
//   Flag     on/off, takes no value:            --json
//   String   takes a text value:                --input logs.txt   or --input=logs.txt
//   Integer  takes a decimal 64-bit integer     --messages 1000    or --messages=1000
//            with inclusive bounds [min, max].
//
// Policies (documented so behaviour is predictable):
//   * Every option may appear at most ONCE. A repeated option (by name or by
//     alias) is rejected with DuplicateOption. This also applies to flags.
//   * A value is given either as "--name=value" or as the next argument. The
//     next argument is accepted as a value unless it starts with "--"; an
//     argument starting with a single "-" is accepted only if it looks like a
//     negative number ("-5"). Use "--name=value" for other text beginning with "-".
//   * Integers: optional leading '-', then digits only (no '+', spaces, hex
//     or decimal point). Out of [min, max] -> OutOfRange; does not fit in
//     64 bits -> IntegerOverflow; anything else malformed -> InvalidNumber.
//   * Positional arguments (words without a leading '-') are rejected
//     (CliErrorKind::UnexpectedValue, kept from M01 for compatibility).
//   * Options from the planned contract that are not implemented yet are
//     rejected with NotImplementedYet, naming the planned milestone.
//   * Declared conflicts (A and B together) are rejected with ConflictingOptions.
//   * The first error stops parsing; the result then holds only that error.
#pragma once

#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace kernivex::core {

enum class OptionKind { Flag, String, Integer };

struct OptionSpec {
    std::string_view name;   // "--messages"
    std::string_view alias;  // "-m" or empty
    OptionKind kind = OptionKind::Flag;
    std::int64_t min_value = std::numeric_limits<std::int64_t>::min();
    std::int64_t max_value = std::numeric_limits<std::int64_t>::max();
};

// M01 type, kept: an on/off option with an optional alias.
struct FlagSpec {
    std::string_view name;   // e.g. "--help"
    std::string_view alias;  // e.g. "-h", or empty
};

struct PlannedOption {
    std::string_view name;       // e.g. "--mode"
    std::string_view milestone;  // e.g. "M08"
};

// Two options that must not be given together.
struct OptionConflict {
    std::string_view first;
    std::string_view second;
};

enum class CliErrorKind {
    None,
    UnknownOption,       // not part of the interface at all
    NotImplementedYet,   // planned interface, not available in this milestone
    UnexpectedValue,     // value on a flag ("--json=1") or a positional word ("hello")
    MissingValue,        // "--messages" with no value
    InvalidNumber,       // "--messages abc", "--messages 1.5", "--messages +5"
    OutOfRange,          // outside [min, max]
    IntegerOverflow,     // does not fit in a signed 64-bit integer
    DuplicateOption,     // given twice
    ConflictingOptions,  // a declared conflict
};

[[nodiscard]] const char* to_string(CliErrorKind kind) noexcept;

struct CliParseResult {
    CliErrorKind error = CliErrorKind::None;
    std::string message;                            // explanation when error != None
    std::set<std::string> flags;                    // canonical names of flags given
    std::map<std::string, std::string> strings;     // canonical name -> text value
    std::map<std::string, std::int64_t> integers;   // canonical name -> integer value

    [[nodiscard]] bool ok() const noexcept { return error == CliErrorKind::None; }

    // True if the option (flag OR value option) was given.
    [[nodiscard]] bool has(std::string_view name) const;
    [[nodiscard]] std::optional<std::string> string_value(std::string_view name) const;
    [[nodiscard]] std::optional<std::int64_t> integer_value(std::string_view name) const;
};

// Full parser (M02).
CliParseResult parse_command_line(std::span<const std::string> arguments,
                                  std::span<const OptionSpec> options,
                                  std::span<const PlannedOption> planned,
                                  std::span<const OptionConflict> conflicts = {});

// M01 interface, kept for the existing programs: on/off flags only.
// Implemented on top of parse_command_line (same policies).
CliParseResult parse_flags(std::span<const std::string> arguments,
                           std::span<const FlagSpec> supported,
                           std::span<const PlannedOption> planned);

// Strict decimal integer parsing used by the parser (exposed for tests).
enum class IntegerParseStatus { Ok, Invalid, Overflow };
[[nodiscard]] IntegerParseStatus parse_decimal_int64(std::string_view text, std::int64_t& value) noexcept;

}  // namespace kernivex::core
