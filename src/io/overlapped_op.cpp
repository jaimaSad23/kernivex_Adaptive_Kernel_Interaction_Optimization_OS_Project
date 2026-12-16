// KERNIVEX - asynchronous operation ownership foundation (M02).
#include "kernivex/io/overlapped_op.hpp"

#include "kernivex/core/clock.hpp"
#include "kernivex/core/log.hpp"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <new>

namespace kernivex::io {

namespace {

std::atomic<std::size_t> g_process_quarantined{0};

// Quarantined operations are moved here and never deleted. The vector itself
// is created with `new` and never destroyed, so even static destruction at
// process exit cannot free memory that Windows may still write into.
std::vector<OverlappedOperation*>& quarantine_list() {
    static auto* list = new std::vector<OverlappedOperation*>();
    return *list;
}

std::mutex& quarantine_mutex() {
    static auto* mutex = new std::mutex();
    return *mutex;
}

}  // namespace

const char* to_string(OperationState state) noexcept {
    switch (state) {
        case OperationState::Free: return "free";
        case OperationState::Prepared: return "prepared";
        case OperationState::Submitted: return "submitted";
        case OperationState::CancelRequested: return "cancel_requested";
        case OperationState::Completed: return "completed";
        case OperationState::Retired: return "retired";
    }
    return "unknown";
}

// ---------------------------------------------------------------------------
// OverlappedOperation
// ---------------------------------------------------------------------------
OverlappedOperation::OverlappedOperation(std::size_t buffer_bytes) : storage_(buffer_bytes) {}

void OverlappedOperation::violation(std::string message) {
    ++violations_;
    last_violation_ = std::move(message);
}

bool OverlappedOperation::transition(OperationState from_a, OperationState from_b, OperationState to,
                                     const char* what) {
    if (state_ != from_a && state_ != from_b) {
        violation(std::string(what) + " is not allowed in state '" + to_string(state_) + "'");
        return false;
    }
    state_ = to;
    return true;
}

bool OverlappedOperation::create_event() {
    if (in_flight()) {
        violation("create_event while in flight");
        return false;
    }
    event_.reset(::CreateEventW(nullptr, TRUE, FALSE, nullptr));
    overlapped_.hEvent = event_.get();
    return event_.valid();
}

bool OverlappedOperation::prepare(std::uint64_t offset, std::size_t length) {
    if (length > storage_.size()) {
        violation("prepare length exceeds the buffer capacity");
        return false;
    }
    if (!transition(OperationState::Free, OperationState::Retired, OperationState::Prepared, "prepare")) {
        return false;
    }
    const HANDLE keep_event = event_.get();
    std::memset(&overlapped_, 0, sizeof(overlapped_));
    overlapped_.hEvent = keep_event;
    if (keep_event != nullptr) {
        ::ResetEvent(keep_event);
    }
    overlapped_.Offset = static_cast<DWORD>(offset & 0xFFFFFFFFull);
    overlapped_.OffsetHigh = static_cast<DWORD>(offset >> 32);
    length_ = length;
    completion_error_ = 0;
    bytes_ = 0;
    cancel_requested_ = false;
    cancel_succeeded_ = false;
    cancel_error_ = 0;
    return true;
}

bool OverlappedOperation::mark_submitted() {
    return transition(OperationState::Prepared, OperationState::Prepared, OperationState::Submitted,
                      "mark_submitted");
}

bool OverlappedOperation::mark_submit_failed(unsigned long error) {
    if (!transition(OperationState::Prepared, OperationState::Prepared, OperationState::Retired,
                    "mark_submit_failed")) {
        return false;
    }
    completion_error_ = error;
    bytes_ = 0;
    return true;
}

bool OverlappedOperation::record_cancel_request(bool cancel_succeeded, unsigned long error) {
    if (!transition(OperationState::Submitted, OperationState::Submitted, OperationState::CancelRequested,
                    "record_cancel_request")) {
        return false;
    }
    cancel_requested_ = true;
    cancel_succeeded_ = cancel_succeeded;
    cancel_error_ = cancel_succeeded ? 0 : error;
    return true;
}

bool OverlappedOperation::record_completion(unsigned long error, std::size_t bytes_transferred) {
    if (state_ == OperationState::Completed || state_ == OperationState::Retired) {
        ++duplicate_completions_;
        violation(std::string("duplicate or unexpected completion in state '") + to_string(state_) + "'");
        return false;
    }
    if (!transition(OperationState::Submitted, OperationState::CancelRequested, OperationState::Completed,
                    "record_completion")) {
        return false;
    }
    completion_error_ = error;
    bytes_ = std::min(bytes_transferred, length_);
    if (bytes_transferred > length_) {
        violation("completion reported more bytes than were submitted");
    }
    return true;
}

bool OverlappedOperation::retire() {
    return transition(OperationState::Completed, OperationState::Completed, OperationState::Retired, "retire");
}

std::span<std::byte> OverlappedOperation::buffer() {
    if (in_flight()) {
        violation("buffer requested while the operation is in flight");
        return {};
    }
    return {storage_.data(), storage_.size()};
}

std::span<const std::byte> OverlappedOperation::result() const noexcept {
    if (state_ != OperationState::Completed) {
        return {};
    }
    return {storage_.data(), bytes_};
}

// ---------------------------------------------------------------------------
// OperationRegistry
// ---------------------------------------------------------------------------
OperationRegistry::OperationRegistry(std::size_t capacity) : capacity_(capacity) {
    operations_.reserve(capacity);
}

OperationRegistry::~OperationRegistry() {
    std::size_t leaked = 0;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        leaked = quarantine_in_flight_locked();
    }
    if (leaked != 0) {
        core::log_error("io.registry", "destroyed with " + std::to_string(leaked) +
                                           " in-flight operation(s); quarantined (memory intentionally not freed)");
    }
}

OverlappedOperation* OperationRegistry::acquire(std::size_t buffer_bytes) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (operations_.size() >= capacity_) {
        return nullptr;
    }
    std::unique_ptr<OverlappedOperation> operation;
    try {
        operation = std::make_unique<OverlappedOperation>(buffer_bytes);
    } catch (const std::bad_alloc&) {
        return nullptr;  // out of memory is reported as "no operation available"
    }
    OverlappedOperation* raw = operation.get();
    operations_.push_back(std::move(operation));
    return raw;
}

bool OperationRegistry::release(OverlappedOperation* operation) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto found = std::find_if(operations_.begin(), operations_.end(),
                                    [operation](const auto& owned) { return owned.get() == operation; });
    if (found == operations_.end() || (*found)->in_flight()) {
        return false;
    }
    operations_.erase(found);
    return true;
}

OverlappedOperation* OperationRegistry::find(const OVERLAPPED* overlapped) const {
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& owned : operations_) {
        if (owned->overlapped() == overlapped) {
            return owned.get();
        }
    }
    return nullptr;
}

std::size_t OperationRegistry::size() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return operations_.size();
}

std::size_t OperationRegistry::in_flight_count() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return static_cast<std::size_t>(std::count_if(operations_.begin(), operations_.end(),
                                                  [](const auto& owned) { return owned->in_flight(); }));
}

std::size_t OperationRegistry::quarantined_count() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return quarantined_;
}

std::size_t OperationRegistry::process_quarantined_total() noexcept { return g_process_quarantined.load(); }

std::size_t OperationRegistry::quarantine_in_flight_locked() {
    std::size_t moved = 0;
    for (auto it = operations_.begin(); it != operations_.end();) {
        if ((*it)->in_flight()) {
            OverlappedOperation* leaked = it->release();  // never deleted
            {
                std::lock_guard<std::mutex> lock(quarantine_mutex());
                quarantine_list().push_back(leaked);
            }
            it = operations_.erase(it);
            ++moved;
        } else {
            ++it;
        }
    }
    quarantined_ += moved;
    g_process_quarantined += moved;
    return moved;
}

OperationRegistry::ShutdownReport OperationRegistry::shutdown(
    std::chrono::milliseconds deadline, const std::function<void(OverlappedOperation&)>& request_cancel,
    const std::function<bool(unsigned long remaining_ms)>& drain) {
    ShutdownReport report;

    // 1. Snapshot in-flight operations needing a cancel request (callbacks run unlocked).
    std::vector<OverlappedOperation*> to_cancel;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (const auto& owned : operations_) {
            if (owned->state() == OperationState::Submitted) {
                to_cancel.push_back(owned.get());
            }
        }
    }
    for (OverlappedOperation* operation : to_cancel) {
        if (request_cancel) {
            request_cancel(*operation);
        }
        ++report.cancel_requests;
    }

    // 2. Wait (bounded) for the remaining completions.
    const std::int64_t frequency = core::QpcClock::frequency();
    const std::optional<std::int64_t> budget_ticks =
        core::duration_to_ticks(core::TimeUnit::Milliseconds, deadline.count(), frequency);
    const core::QpcTicks start = core::QpcClock::now();
    while (in_flight_count() != 0 && drain) {
        const std::optional<std::int64_t> used = core::elapsed_ticks(start, core::QpcClock::now());
        if (!budget_ticks || !used || *used >= *budget_ticks) {
            break;
        }
        const std::optional<std::int64_t> remaining =
            core::ticks_to(core::TimeUnit::Milliseconds, *budget_ticks - *used, frequency);
        const unsigned long remaining_ms =
            remaining ? static_cast<unsigned long>(std::max<std::int64_t>(*remaining, 1)) : 1UL;
        const std::size_t before = in_flight_count();
        if (!drain(remaining_ms)) {
            continue;  // nothing arrived this round; the loop re-checks the deadline
        }
        const std::size_t after = in_flight_count();
        if (after < before) {
            report.completed += before - after;
        }
    }

    // 3. Retire and free everything that is no longer in flight; quarantine the rest.
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto it = operations_.begin(); it != operations_.end();) {
        OverlappedOperation& operation = **it;
        if (operation.state() == OperationState::Completed) {
            operation.retire();
        }
        if (!operation.in_flight()) {
            it = operations_.erase(it);
            ++report.released;
        } else {
            ++it;
        }
    }
    report.quarantined = quarantine_in_flight_locked();
    if (report.quarantined != 0) {
        core::log_error("io.registry", "shutdown deadline passed with " + std::to_string(report.quarantined) +
                                           " operation(s) still in flight; quarantined (memory intentionally not freed)");
    }
    return report;
}

}  // namespace kernivex::io
