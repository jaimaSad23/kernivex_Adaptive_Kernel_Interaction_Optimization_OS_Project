// KERNIVEX - process exit codes (contract: docs/project_spec.md section 6.4).
#pragma once

namespace kernivex::exit_code {

inline constexpr int kSuccess = 0;
inline constexpr int kRuntimeError = 1;
inline constexpr int kUsageError = 2;
inline constexpr int kIntegrityFailure = 3;
inline constexpr int kTimeout = 4;
inline constexpr int kCapabilityUnsupported = 5;
inline constexpr int kMigrationAmbiguous = 6;

}  // namespace kernivex::exit_code
