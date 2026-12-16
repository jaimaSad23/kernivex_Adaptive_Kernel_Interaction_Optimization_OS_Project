// KERNIVEX - minimal command-line parser implementation.
#include "kernivex/core/cli.hpp"

namespace kernivex::core {

namespace {

const FlagSpec* find_supported(std::span<const FlagSpec> supported, std::string_view name) {
    for (const FlagSpec& spec : supported) {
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

}  // namespace

CliParseResult parse_flags(std::span<const std::string> arguments,
                           std::span<const FlagSpec> supported,
                           std::span<const PlannedOption> planned) {
    CliParseResult result;

    for (const std::string& argument : arguments) {
        const std::string_view text(argument);

        if (text.empty() || text.front() != '-') {
            result.error = CliErrorKind::UnexpectedValue;
            result.message = "unexpected argument '" + argument +
                             "' (this milestone accepts only on/off options that start with --)";
            return result;
        }

        // Split "--name=value" so that "--mode=drab" is recognised as --mode.
        const std::size_t equals = text.find('=');
        const std::string_view name = text.substr(0, equals);
        const bool has_value = equals != std::string_view::npos;

        if (const FlagSpec* spec = find_supported(supported, name)) {
            if (has_value) {
                result.error = CliErrorKind::UnexpectedValue;
                result.message = "option '" + std::string(spec->name) + "' does not take a value";
                return result;
            }
            result.flags.insert(std::string(spec->name));
            continue;
        }

        if (const PlannedOption* option = find_planned(planned, name)) {
            result.error = CliErrorKind::NotImplementedYet;
            result.message = "option '" + std::string(option->name) +
                             "' is part of the planned interface but is not implemented yet "
                             "(planned for milestone " +
                             std::string(option->milestone) + ")";
            return result;
        }

        result.error = CliErrorKind::UnknownOption;
        result.message = "unknown option '" + std::string(name) + "'";
        return result;
    }

    return result;
}

}  // namespace kernivex::core
