// KERNIVEX - optional Windows I/O Ring probe.
//
// The I/O ring API (ioringapi.h) needs Windows build 22000 or later. To keep
// the executables able to start on systems without it, this file never calls
// the I/O ring functions directly: it looks them up at run time with
// GetProcAddress. If they are missing, the probe reports "unsupported" and the
// rest of the program is unaffected. This probe never changes the exit code.
//
// What it checks, in order:
//   1. the functions exist (kernel32.dll first, then kernelbase.dll);
//   2. QueryIoRingCapabilities: maximum version, queue sizes, feature flags
//      (including IORING_FEATURE_UM_EMULATION = user-mode emulation);
//   3. CreateIoRing + IsIoRingOpSupported for the operation codes in the header;
//   4. one real read: BuildIoRingReadFile + SubmitIoRing + PopIoRingCompletion;
//   5. a multi-operation submission: four reads queued, then ONE SubmitIoRing call.
// The documentation page does not state which kind of file handle reads need,
// so step 4 tries a handle opened with FILE_FLAG_OVERLAPPED first, then a
// normal handle, and records which one worked.
#include "probe_internal.hpp"

#include "kernivex/core/handle.hpp"

#include <cstdio>
#include <cstring>
#include <memory>
#include <utility>
#include <vector>

#if defined(__has_include)
#if __has_include(<ioringapi.h>)
#include <ioringapi.h>
#define KERNIVEX_HAS_IORING_HEADER 1
#endif
#endif

#if defined(KERNIVEX_HAS_IORING_HEADER) && defined(NTDDI_WIN10_CO) && \
    (NTDDI_VERSION >= NTDDI_WIN10_CO)
#define KERNIVEX_IORING_DECLARATIONS 1
#endif

namespace kernivex::telemetry {

using namespace detail;

#if !defined(KERNIVEX_IORING_DECLARATIONS)

ProbeResult probe_ioring() {
    ProbeResult result = make_result("ioring", "Windows I/O Ring (optional)", true);
    set_unsupported(result,
                    "this build's Windows SDK headers do not declare the I/O ring API "
                    "(ioringapi.h at NTDDI_WIN10_CO); probe skipped");
    return result;
}

#else

namespace {

using QueryIoRingCapabilitiesFn = decltype(&::QueryIoRingCapabilities);
using CreateIoRingFn = decltype(&::CreateIoRing);
using CloseIoRingFn = decltype(&::CloseIoRing);
using IsIoRingOpSupportedFn = decltype(&::IsIoRingOpSupported);
using BuildIoRingReadFileFn = decltype(&::BuildIoRingReadFile);
using SubmitIoRingFn = decltype(&::SubmitIoRing);
using PopIoRingCompletionFn = decltype(&::PopIoRingCompletion);

struct IoRingApi {
    QueryIoRingCapabilitiesFn query_capabilities = nullptr;
    CreateIoRingFn create = nullptr;
    CloseIoRingFn close = nullptr;
    IsIoRingOpSupportedFn is_op_supported = nullptr;
    BuildIoRingReadFileFn build_read = nullptr;
    SubmitIoRingFn submit = nullptr;
    PopIoRingCompletionFn pop_completion = nullptr;
    std::string module;          // DLL that exported QueryIoRingCapabilities
    std::string missing;         // first missing function name, if any

    [[nodiscard]] bool complete() const noexcept { return missing.empty(); }
};

template <typename Function>
Function find_export(const char* name, std::string* found_in) {
    for (const wchar_t* module_name : {L"kernel32.dll", L"kernelbase.dll"}) {
        HMODULE module = ::GetModuleHandleW(module_name);
        if (module == nullptr) {
            continue;
        }
        if (FARPROC address = ::GetProcAddress(module, name)) {
            if (found_in != nullptr) {
                *found_in = (module_name[6] == L'b') ? "kernelbase.dll" : "kernel32.dll";
            }
            return reinterpret_cast<Function>(reinterpret_cast<void*>(address));
        }
    }
    return nullptr;
}

IoRingApi load_api() {
    IoRingApi api;
    api.query_capabilities = find_export<QueryIoRingCapabilitiesFn>("QueryIoRingCapabilities", &api.module);
    api.create = find_export<CreateIoRingFn>("CreateIoRing", nullptr);
    api.close = find_export<CloseIoRingFn>("CloseIoRing", nullptr);
    api.is_op_supported = find_export<IsIoRingOpSupportedFn>("IsIoRingOpSupported", nullptr);
    api.build_read = find_export<BuildIoRingReadFileFn>("BuildIoRingReadFile", nullptr);
    api.submit = find_export<SubmitIoRingFn>("SubmitIoRing", nullptr);
    api.pop_completion = find_export<PopIoRingCompletionFn>("PopIoRingCompletion", nullptr);

    const std::pair<bool, const char*> required[] = {
        {api.query_capabilities != nullptr, "QueryIoRingCapabilities"},
        {api.create != nullptr, "CreateIoRing"},
        {api.close != nullptr, "CloseIoRing"},
        {api.is_op_supported != nullptr, "IsIoRingOpSupported"},
        {api.build_read != nullptr, "BuildIoRingReadFile"},
        {api.submit != nullptr, "SubmitIoRing"},
        {api.pop_completion != nullptr, "PopIoRingCompletion"},
    };
    for (const auto& [present, name] : required) {
        if (!present) {
            api.missing = name;
            break;
        }
    }
    return api;
}

std::string hresult_hex(HRESULT value) {
    char buffer[16];
    std::snprintf(buffer, sizeof(buffer), "0x%08lX", static_cast<unsigned long>(value));
    return buffer;
}

// Deletes the probe's temporary file when the probe ends.
struct TempFileRemover {
    std::wstring path;
    ~TempFileRemover() {
        if (!path.empty()) {
            ::DeleteFileW(path.c_str());
        }
    }
};

// Buffers handed to the ring. Kept on the heap so they can be deliberately
// leaked if an operation never completes (Windows may still write into them).
struct ReadBuffers {
    std::vector<std::vector<unsigned char>> chunks;
};

enum class RingOutcome { Ok, Failed, StillPending };

// Queues `count` reads of `chunk` bytes (read i at offset i*chunk), submits them
// with ONE SubmitIoRing call and collects every completion (bounded: 10 s).
RingOutcome submit_reads(const IoRingApi& api, HIORING ring, HANDLE file, ReadBuffers& buffers,
                         UINT32 count, UINT32 chunk, UINT32& submitted, std::string& what,
                         HRESULT& failure) {
    submitted = 0;
    buffers.chunks.assign(count, std::vector<unsigned char>(chunk, 0));

    for (UINT32 index = 0; index < count; ++index) {
        const HRESULT built = api.build_read(
            ring, IoRingHandleRefFromHandle(file),
            IoRingBufferRefFromPointer(buffers.chunks[index].data()), chunk,
            static_cast<UINT64>(index) * chunk, static_cast<UINT_PTR>(index + 1), IOSQE_FLAGS_NONE);
        if (FAILED(built)) {
            // Entries that were built but never submitted are not running yet.
            what = "BuildIoRingReadFile";
            failure = built;
            return RingOutcome::Failed;
        }
    }

    const HRESULT submit_result = api.submit(ring, count, kLongWaitMs, &submitted);
    if (FAILED(submit_result)) {
        what = "SubmitIoRing";
        failure = submit_result;
        if (submitted == 0) {
            return RingOutcome::Failed;
        }
        // Some entries were submitted: still collect their completions below.
    }

    std::vector<bool> seen(count, false);
    UINT32 collected = 0;
    bool any_error = false;
    const std::int64_t deadline = qpc_now() + qpc_frequency() * 10;
    while (collected < submitted && qpc_now() < deadline) {
        IORING_CQE completion{};
        const HRESULT popped = api.pop_completion(ring, &completion);
        if (popped == S_OK) {
            ++collected;
            const UINT_PTR tag = completion.UserData;
            if (tag >= 1 && tag <= count && !seen[tag - 1] && SUCCEEDED(completion.ResultCode) &&
                completion.Information == chunk) {
                seen[tag - 1] = true;
            } else {
                any_error = true;
                if (FAILED(completion.ResultCode)) {
                    what = "read completion";
                    failure = completion.ResultCode;
                }
            }
        } else if (popped == S_FALSE) {
            ::Sleep(1);  // completion queue empty for now
        } else {
            what = "PopIoRingCompletion";
            failure = popped;
            return collected < submitted ? RingOutcome::StillPending : RingOutcome::Failed;
        }
    }

    if (collected < submitted) {
        what = "waiting for read completions";
        return RingOutcome::StillPending;
    }
    if (FAILED(submit_result) || submitted != count || any_error) {
        if (what.empty()) {
            what = "read completion";
        }
        return RingOutcome::Failed;
    }
    return RingOutcome::Ok;
}

}  // namespace

ProbeResult probe_ioring() {
    ProbeResult result = make_result("ioring", "Windows I/O Ring (optional)", true);

    // 1. Look up the functions at run time.
    const IoRingApi api = load_api();
    if (!api.complete()) {
        set_unsupported(result, "I/O ring function '" + api.missing +
                                    "' is not exported by kernel32.dll or kernelbase.dll");
        return result;
    }
    result.facts.push_back(ProbeFact::str("exported_by", api.module));

    // 2. Capabilities.
    IORING_CAPABILITIES capabilities{};
    const HRESULT queried = api.query_capabilities(&capabilities);
    if (FAILED(queried)) {
        result.hresult = queried;
        set_unsupported(result, "QueryIoRingCapabilities failed with HRESULT " + hresult_hex(queried));
        return result;
    }
    const auto feature_bits = static_cast<std::uint64_t>(capabilities.FeatureFlags);
    const bool user_mode_emulation = (feature_bits & IORING_FEATURE_UM_EMULATION) != 0;
    result.facts.push_back(ProbeFact::i64("max_version", static_cast<std::int64_t>(capabilities.MaxVersion)));
    result.facts.push_back(ProbeFact::u64("max_submission_queue_size", capabilities.MaxSubmissionQueueSize));
    result.facts.push_back(ProbeFact::u64("max_completion_queue_size", capabilities.MaxCompletionQueueSize));
    result.facts.push_back(ProbeFact::u64("feature_flags", feature_bits));
    result.facts.push_back(ProbeFact::flag("user_mode_emulation", user_mode_emulation));
    result.facts.push_back(ProbeFact::flag(
        "set_completion_event_feature", (feature_bits & IORING_FEATURE_SET_COMPLETION_EVENT) != 0));

    // 3. Create a small ring and ask which operations it supports.
    IORING_CREATE_FLAGS flags{};
    flags.Required = IORING_CREATE_REQUIRED_FLAGS_NONE;
    flags.Advisory = IORING_CREATE_ADVISORY_FLAGS_NONE;
    HIORING ring = nullptr;
    const HRESULT created = api.create(capabilities.MaxVersion, flags, 8, 16, &ring);
    if (FAILED(created) || ring == nullptr) {
        result.hresult = created;
        set_unsupported(result, "CreateIoRing failed with HRESULT " + hresult_hex(created));
        return result;
    }
    bool close_ring = true;  // set to false only on the deliberate-leak path
    class RingCloser {
    public:
        RingCloser(CloseIoRingFn close, HIORING ring, const bool& enabled) noexcept
            : close_(close), ring_(ring), enabled_(enabled) {}
        ~RingCloser() {
            if (enabled_ && ring_ != nullptr) {
                close_(ring_);
            }
        }
        RingCloser(const RingCloser&) = delete;
        RingCloser& operator=(const RingCloser&) = delete;

    private:
        CloseIoRingFn close_;
        HIORING ring_;
        const bool& enabled_;
    };
    const RingCloser closer(api.close, ring, close_ring);

    struct OpName {
        IORING_OP_CODE code;
        const char* name;
    };
    const OpName operations[] = {
        {IORING_OP_NOP, "op_nop"},
        {IORING_OP_READ, "op_read"},
        {IORING_OP_REGISTER_FILES, "op_register_files"},
        {IORING_OP_REGISTER_BUFFERS, "op_register_buffers"},
        {IORING_OP_CANCEL, "op_cancel"},
    };
    bool read_supported = false;
    for (const OpName& operation : operations) {
        const bool supported = api.is_op_supported(ring, operation.code) != FALSE;
        result.facts.push_back(ProbeFact::flag(operation.name, supported));
        if (operation.code == IORING_OP_READ) {
            read_supported = supported;
        }
    }
    if (!read_supported) {
        set_unsupported(result, "an I/O ring was created, but IORING_OP_READ is not supported");
        return result;
    }

    // 4. Prepare a 16 KiB test file with known content (normal synchronous I/O).
    constexpr UINT32 kChunk = 4096;
    constexpr UINT32 kChunks = 4;
    constexpr std::size_t kFileSize = static_cast<std::size_t>(kChunk) * kChunks;
    TempFileRemover remover{temp_file_path(L"ioring")};
    std::vector<unsigned char> expected(kFileSize);
    fill_pattern(expected.data(), kFileSize, 61);
    {
        core::UniqueHandle writer(::CreateFileW(remover.path.c_str(), GENERIC_WRITE, 0, nullptr,
                                                CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY, nullptr));
        if (!writer) {
            set_failed(result, "CreateFileW (I/O ring test file)", ::GetLastError());
            return result;
        }
        DWORD written = 0;
        if (!::WriteFile(writer.get(), expected.data(), static_cast<DWORD>(kFileSize), &written, nullptr) ||
            written != kFileSize) {
            set_failed(result, "WriteFile (I/O ring test file)", ::GetLastError());
            return result;
        }
    }

    // 5. Single read, trying an overlapped handle first and a normal handle second.
    const DWORD handle_modes[] = {FILE_FLAG_OVERLAPPED, 0};
    const char* handle_mode_names[] = {"overlapped", "synchronous"};
    int working_mode = -1;
    std::string last_what;
    HRESULT last_failure = S_OK;
    core::UniqueHandle reader;
    for (int mode = 0; mode < 2 && working_mode < 0; ++mode) {
        reader.reset(::CreateFileW(remover.path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                   OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | handle_modes[mode], nullptr));
        if (!reader) {
            set_failed(result, "CreateFileW (I/O ring reader)", ::GetLastError());
            return result;
        }
        auto buffers = std::make_unique<ReadBuffers>();
        UINT32 submitted = 0;
        std::string what;
        HRESULT failure = S_OK;
        const RingOutcome outcome =
            submit_reads(api, ring, reader.get(), *buffers, 1, kChunk, submitted, what, failure);
        if (outcome == RingOutcome::StillPending) {
            buffers.release();  // deliberate leak: the ring may still write into these buffers
            reader.release();
            close_ring = false;
            result.hresult = failure;
            set_failed_message(result, "a single I/O ring read did not complete (" + what + ")");
            return result;
        }
        if (outcome == RingOutcome::Ok &&
            std::memcmp(buffers->chunks[0].data(), expected.data(), kChunk) == 0) {
            working_mode = mode;
        } else {
            last_what = what.empty() ? "read data comparison" : what;
            last_failure = failure;
            result.facts.push_back(ProbeFact::str(std::string("single_read_") + handle_mode_names[mode],
                                                  last_what + " " + hresult_hex(failure)));
        }
    }
    if (working_mode < 0) {
        result.hresult = last_failure;
        set_failed_message(result, "I/O ring single read failed with both handle kinds (last: " +
                                       last_what + ", HRESULT " + hresult_hex(last_failure) + ")");
        return result;
    }
    result.facts.push_back(ProbeFact::str("read_handle_mode", handle_mode_names[working_mode]));

    // 6. Multi-operation submission: four reads, one SubmitIoRing call.
    auto buffers = std::make_unique<ReadBuffers>();
    UINT32 submitted = 0;
    std::string what;
    HRESULT failure = S_OK;
    const RingOutcome outcome =
        submit_reads(api, ring, reader.get(), *buffers, kChunks, kChunk, submitted, what, failure);
    result.facts.push_back(ProbeFact::u64("multi_submit_entries_submitted", submitted));
    if (outcome == RingOutcome::StillPending) {
        buffers.release();
        reader.release();
        close_ring = false;
        result.hresult = failure;
        set_failed_message(result, "multi-operation I/O ring submission did not complete (" + what + ")");
        return result;
    }
    if (outcome != RingOutcome::Ok) {
        result.hresult = failure;
        set_failed_message(result, "multi-operation I/O ring submission failed (" + what +
                                       ", HRESULT " + hresult_hex(failure) + ")");
        return result;
    }
    for (UINT32 index = 0; index < kChunks; ++index) {
        if (std::memcmp(buffers->chunks[index].data(), expected.data() + index * kChunk, kChunk) != 0) {
            set_failed_message(result, "data from the multi-operation submission was wrong");
            return result;
        }
    }
    result.facts.push_back(ProbeFact::flag("multi_operation_submission_ok", true));

    set_supported(result, std::string("ring created; 1 read and then 4 reads in one SubmitIoRing "
                                      "call verified (") +
                              handle_mode_names[working_mode] + " handle; user-mode emulation flag: " +
                              (user_mode_emulation ? "yes" : "no") + ")");
    return result;
}

#endif  // KERNIVEX_IORING_DECLARATIONS

}  // namespace kernivex::telemetry
