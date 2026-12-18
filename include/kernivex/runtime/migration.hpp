#pragma once
#include "kernivex/runtime/measurement.hpp"
namespace kernivex::runtime {
// Internal test hooks: no CLI fault injection. Only the first requested
// migration uses a fault; ordinary policy runs use none.
enum class MigrationFault { none, before_prepare, reject_prepare, after_prepare, after_drain, drop_commit_ack };
struct MigrationStats {
    std::uint64_t count=0, rollbacks=0, pause_ns=0;
    transport::Kind final_kind=transport::Kind::pipe;
};
struct EpochCounters {
    transport::Stats completed{}, baseline{};
    void retire(const transport::ITransport& old,const transport::ITransport& next) noexcept;
    transport::Stats total(const transport::ITransport& current) const noexcept;
};
core::Result<bool> migrate_producer(process::ProducerSession& session,
    std::unique_ptr<transport::ITransport>& data, const memory::Budget& budget,
    EpochCounters& counters, transport::Kind target, std::uint64_t boundary,
    transport::Notify notify, process::Deadline deadline, MigrationFault fault=MigrationFault::none);
// Called only on a validated rendezvous marker on the old data transport.
core::Result<void> migrate_consumer(process::ConsumerSession& session,
    std::unique_ptr<transport::ITransport>& data,const memory::Budget& budget,
    EpochCounters& counters,std::uint64_t boundary,process::Deadline deadline);
}
