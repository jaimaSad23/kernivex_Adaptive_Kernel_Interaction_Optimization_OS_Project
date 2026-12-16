// KERNIVEX - ownership and lifecycle foundation for asynchronous I/O (M02).
//
// This is the FOUNDATION for the future IOCP engine (M10) and I/O ring
// backend (M10B). It is not an execution engine: it never calls ReadFile,
// WriteFile, CancelIoEx or GetQueuedCompletionStatus itself. The caller
// performs the Win32 call and then REPORTS what happened, and the operation
// object checks that the report is a legal lifecycle step.
//
// Lifecycle (architecture.md section 5.3, invariants IO-I1 and IO-I2):
//
//   Free -prepare-> Prepared -mark_submitted-> Submitted -record_completion-> Completed -retire-> Retired
//                       |                         |                                         |
//                       |                         +-record_cancel_request-> CancelRequested -+ (record_completion)
//                       +-mark_submit_failed-> Retired   (the call failed at once: no completion will come)
//   Retired -prepare-> Prepared   (an operation object can be reused)
//
// Rules:
//   * IO-I1  While "in flight" (Submitted or CancelRequested) Windows may read
//            or write the OVERLAPPED and the buffer. The object refuses to hand
//            out its writable buffer, refuses prepare(), and the registry
//            refuses to free it.
//   * IO-I2  Every submitted operation produces exactly ONE completion, even
//            after cancellation. A second completion report is detected as a
//            duplicate (violation) and ignored.
//   * Cancellation request != retirement. CancelIoEx only ASKS Windows to stop;
//            the operation stays in flight until its completion arrives. The
//            result of the cancel request (cancel_error) is stored separately
//            from the final completion status (completion_error). Final status
//            ERROR_OPERATION_ABORTED (995) means it really was cancelled.
//   * Shutdown: OperationRegistry::shutdown() requests cancellation, waits
//            (bounded) for completions, and if an operation STILL has not
//            completed at the deadline, QUARANTINES it: the memory is
//            deliberately never freed, and the count is reported. A small,
//            reported leak is safe; freeing memory Windows may write into is not.
//
// Thread safety (M02): an OverlappedOperation is used by one thread at a time.
// OperationRegistry methods are internally locked. M10 adds the completion
// thread and revisits this.
#pragma once

#include "kernivex/core/handle.hpp"
#include "kernivex/core/platform.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <vector>

namespace kernivex::io {

enum class OperationState { Free, Prepared, Submitted, CancelRequested, Completed, Retired };

[[nodiscard]] const char* to_string(OperationState state) noexcept;

class OverlappedOperation {
public:
    explicit OverlappedOperation(std::size_t buffer_bytes);
    ~OverlappedOperation() = default;

    // The OVERLAPPED address is given to Windows, so the object must never move.
    OverlappedOperation(const OverlappedOperation&) = delete;
    OverlappedOperation& operator=(const OverlappedOperation&) = delete;
    OverlappedOperation(OverlappedOperation&&) = delete;
    OverlappedOperation& operator=(OverlappedOperation&&) = delete;

    // Optional manual-reset event for event-based completion (owned).
    // Only allowed while not in flight. Returns false if CreateEventW failed.
    bool create_event();
    [[nodiscard]] HANDLE event() const noexcept { return event_.get(); }

    // Free/Retired -> Prepared. Clears the OVERLAPPED (keeping the event),
    // sets the file offset and the number of buffer bytes the call will use.
    bool prepare(std::uint64_t offset, std::size_t length);

    // Prepared -> Submitted: the Win32 call returned TRUE, or FALSE with
    // ERROR_IO_PENDING, so exactly one completion WILL be delivered.
    bool mark_submitted();

    // Prepared -> Retired: the Win32 call failed immediately with `error`;
    // no completion will be delivered.
    bool mark_submit_failed(unsigned long error);

    // Submitted -> CancelRequested. Record what CancelIoEx returned:
    // cancel_succeeded = its BOOL result, error = GetLastError() if it failed
    // (ERROR_NOT_FOUND means the operation was already completing).
    // The operation is still in flight afterwards.
    bool record_cancel_request(bool cancel_succeeded, unsigned long error);

    // Submitted/CancelRequested -> Completed with the FINAL status (0 = success).
    // A second report is a duplicate completion: counted as a violation, ignored.
    bool record_completion(unsigned long error, std::size_t bytes_transferred);

    // Completed -> Retired: the caller has finished using the result.
    bool retire();

    [[nodiscard]] OperationState state() const noexcept { return state_; }
    [[nodiscard]] bool in_flight() const noexcept {
        return state_ == OperationState::Submitted || state_ == OperationState::CancelRequested;
    }

    // Raw OVERLAPPED pointer for the Win32 call (stable for the object's life).
    [[nodiscard]] OVERLAPPED* overlapped() noexcept { return &overlapped_; }
    [[nodiscard]] const OVERLAPPED* overlapped() const noexcept { return &overlapped_; }

    // Writable buffer for preparing data (e.g. before WriteFile) or as the
    // ReadFile destination. EMPTY while in flight (IO-I1); a request while in
    // flight is counted as a violation.
    [[nodiscard]] std::span<std::byte> buffer();
    // Pointer for the Win32 call; valid from prepare() until retirement.
    [[nodiscard]] void* io_buffer() noexcept { return storage_.data(); }
    [[nodiscard]] std::size_t io_length() const noexcept { return length_; }
    [[nodiscard]] std::size_t capacity() const noexcept { return storage_.size(); }

    // Result data: only while Completed (bytes_transferred bytes); else empty.
    [[nodiscard]] std::span<const std::byte> result() const noexcept;

    [[nodiscard]] unsigned long completion_error() const noexcept { return completion_error_; }
    [[nodiscard]] std::size_t bytes_transferred() const noexcept { return bytes_; }
    [[nodiscard]] bool cancel_requested() const noexcept { return cancel_requested_; }
    [[nodiscard]] bool cancel_request_succeeded() const noexcept { return cancel_succeeded_; }
    [[nodiscard]] unsigned long cancel_error() const noexcept { return cancel_error_; }
    [[nodiscard]] bool was_cancelled() const noexcept { return completion_error_ == ERROR_OPERATION_ABORTED; }

    // Rule violations detected (illegal transitions, duplicate completions,
    // buffer requested while in flight).
    [[nodiscard]] std::size_t violations() const noexcept { return violations_; }
    [[nodiscard]] std::size_t duplicate_completions() const noexcept { return duplicate_completions_; }
    [[nodiscard]] const std::string& last_violation() const noexcept { return last_violation_; }

private:
    bool transition(OperationState from_a, OperationState from_b, OperationState to, const char* what);
    void violation(std::string message);

    OVERLAPPED overlapped_{};
    std::vector<std::byte> storage_;
    std::size_t length_ = 0;
    core::UniqueHandle event_;
    OperationState state_ = OperationState::Free;
    unsigned long completion_error_ = 0;
    std::size_t bytes_ = 0;
    bool cancel_requested_ = false;
    bool cancel_succeeded_ = false;
    unsigned long cancel_error_ = 0;
    std::size_t violations_ = 0;
    std::size_t duplicate_completions_ = 0;
    std::string last_violation_;
};

// Owns a bounded set of operations, maps completion OVERLAPPED pointers back
// to their owner, and guarantees that no in-flight operation is ever freed.
class OperationRegistry {
public:
    explicit OperationRegistry(std::size_t capacity);
    // In-flight operations still owned at destruction are QUARANTINED (leaked
    // on purpose, counted, and reported through the log), never freed.
    ~OperationRegistry();

    OperationRegistry(const OperationRegistry&) = delete;
    OperationRegistry& operator=(const OperationRegistry&) = delete;

    // New operation with `buffer_bytes` of storage; nullptr when full or if
    // memory allocation fails.
    [[nodiscard]] OverlappedOperation* acquire(std::size_t buffer_bytes);

    // Frees an operation that is NOT in flight. Returns false (and frees
    // nothing) for an in-flight or unknown operation.
    bool release(OverlappedOperation* operation);

    // Completion dispatch: owner of an OVERLAPPED, or nullptr if unknown.
    [[nodiscard]] OverlappedOperation* find(const OVERLAPPED* overlapped) const;

    [[nodiscard]] std::size_t size() const;
    [[nodiscard]] std::size_t capacity() const noexcept { return capacity_; }
    [[nodiscard]] std::size_t in_flight_count() const;
    // Operations quarantined by THIS registry so far.
    [[nodiscard]] std::size_t quarantined_count() const;

    struct ShutdownReport {
        std::size_t cancel_requests = 0;  // request_cancel calls made
        std::size_t completed = 0;        // completions recorded during shutdown
        std::size_t released = 0;         // operations freed
        std::size_t quarantined = 0;      // still in flight at the deadline: leaked on purpose
        [[nodiscard]] bool clean() const noexcept { return quarantined == 0; }
    };

    // request_cancel(op): called once for each in-flight operation without a
    // cancel request; it should call CancelIoEx and op.record_cancel_request().
    // drain(remaining_ms): should wait up to remaining_ms for completions and
    // report them with record_completion(); return false if nothing arrived.
    // The registry lock is NOT held while these callbacks run.
    ShutdownReport shutdown(std::chrono::milliseconds deadline,
                            const std::function<void(OverlappedOperation&)>& request_cancel,
                            const std::function<bool(unsigned long remaining_ms)>& drain);

    // Total operations quarantined by all registries in this process.
    [[nodiscard]] static std::size_t process_quarantined_total() noexcept;

private:
    std::size_t quarantine_in_flight_locked();

    std::size_t capacity_;
    mutable std::mutex mutex_;
    std::vector<std::unique_ptr<OverlappedOperation>> operations_;
    std::size_t quarantined_ = 0;
};

}  // namespace kernivex::io
