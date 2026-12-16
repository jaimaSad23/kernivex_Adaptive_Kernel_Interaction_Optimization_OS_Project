// KERNIVEX - minimal command-line parser for M01.
//
// M01 programs accept only on/off flags (for example --help, --json).
// The parser never ignores anything it does not understand:
//   * a supported flag is recorded;
//   * an option from the planned contract (docs/project_spec.md section 6) that
//     is not implemented yet is rejected with a "not implemented yet" message;
//   * anything else is rejected as unknown.
// A full value-taking parser arrives with the benchmark options in later milestones.
#pragma once

#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace kernivex::core {

struct FlagSpec {
    std::string_view name;   // e.g. "--help"
    std::string_view alias;  // e.g. "-h", or empty
};

struct PlannedOption {
    std::string_view name;       // e.g. "--mode"
    std::string_view milestone;  // e.g. "M08"
};

enum class CliErrorKind {
    None,
    UnknownOption,         // not part of the interface at all
    NotImplementedYet,     // part of the planned interface, not available in this milestone
    UnexpectedValue,       // "--json=1" or a stray word such as "hello"
};

struct CliParseResult {
    CliErrorKind error = CliErrorKind::None;
    std::string message;             // human-readable explanation when error != None
    std::set<std::string> flags;     // canonical names of supported flags that were given

    [[nodiscard]] bool ok() const noexcept { return error == CliErrorKind::None; }
    [[nodiscard]] bool has(std::string_view flag) const {
        return flags.find(std::string(flag)) != flags.end();
    }
};

CliParseResult parse_flags(std::span<const std::string> arguments,
                           std::span<const FlagSpec> supported,
                           std::span<const PlannedOption> planned);

}  // namespace kernivex::core
