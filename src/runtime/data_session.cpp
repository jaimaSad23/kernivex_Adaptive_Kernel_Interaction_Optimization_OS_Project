#include "kernivex/runtime/data_session.hpp"
#include "kernivex/runtime/log_records.hpp"
#include "kernivex/runtime/migration.hpp"
#include "kernivex/protocol/crc32.hpp"
#include <limits>
#include <algorithm>
#include <optional>

namespace kernivex::runtime {
namespace {
using protocol::Type;
using process::initial_epoch;
core::Error invalid(const char* msg) { return core::Error::kernivex("data session", msg, exit_code::kIntegrityFailure); }
core::Error state_error() { return core::Error::kernivex("data session", "invalid lifecycle", exit_code::kRuntimeError); }
void put64(std::span<std::uint8_t> b, std::uint64_t v) noexcept {
    for (unsigned i = 0; i < 8; ++i) b[i] = static_cast<std::uint8_t>(v >> (8*i));
}
std::uint64_t get64(std::span<const std::uint8_t> b) noexcept {
    std::uint64_t v = 0;
    for (unsigned i = 0; i < 8; ++i) v |= std::uint64_t(b[i]) << (8*i);
    return v;
}
}
void Digest::add(std::uint64_t sequence, std::span<const std::uint8_t> payload) noexcept {
    const auto crc = protocol::crc32(payload);
    auto byte = [&](std::uint8_t b) { checksum = (checksum ^ b) * 1099511628211ull; };
    for (unsigned i = 0; i < 8; ++i) byte(static_cast<std::uint8_t>(sequence >> (i*8)));
    for (unsigned i = 0; i < 4; ++i) byte(static_cast<std::uint8_t>(crc >> (i*8)));
    ++count;
}
Feedback encode_feedback(Digest digest) noexcept {
    Feedback result{};
    put64(std::span(result).first(8), digest.count);
    put64(std::span(result).subspan(8), digest.checksum);
    return result;
}
core::Result<Digest> decode_feedback(std::span<const std::uint8_t> bytes) {
    if (bytes.size() != Feedback{}.size()) return invalid("wrong feedback size");
    return Digest{get64(bytes.first(8)), get64(bytes.subspan(8))};
}
core::Result<std::unique_ptr<transport::ITransport>> begin_data(process::ProducerSession& session,
    transport::Kind kind, const memory::Budget& budget, process::Deadline d, std::uint32_t slots, const MeasurementConfig* measured) {
    if (session.state() != process::State::ready || !session.control()) return state_error();
    auto data = transport::listen(kind, session.identity().id, initial_epoch, budget, slots);
    if (!data) return data.error();
    auto offer = transport::encode_offer(data.value()->offer());
    if (!offer) return offer.error();
    MeasuredOffer extended{};
    std::span<const std::uint8_t> offered=offer.value();
    if(measured) {
        auto encoded=encode_measured_offer(data.value()->offer(),*measured);
        if(!encoded) return encoded.error();
        extended=encoded.value(); offered=extended;
    }
    auto step = session.control()->send(Type::data_offer, initial_epoch, offered, d);
    if (!step) return step.error();
    step = data.value()->accept(session.child_pid(), session.child_handle(), session.identity().token, d);
    if (!step) return step.error();
    if(measured&&measured->iocp) {step=data.value()->enable_iocp();if(!step) return step.error();}
    auto frame = session.control()->receive(d);
    if (!frame) return frame.error();
    if (frame.value().fields.type == Type::error) return decode_peer_error(frame.value().payload);
    if (frame.value().fields.type != Type::data_ready || frame.value().fields.epoch != initial_epoch)
        return invalid("expected DATA_READY");
    if (!std::ranges::equal(frame.value().payload,offered)) return invalid("DATA_READY endpoint mismatch");
    step = session.mark_running();
    if (!step) return step.error();
    return std::move(data).value();
}
core::Result<Digest> finish_data(process::ProducerSession& session, transport::ITransport& data,
    Digest expected, process::Deadline d) {
    if (session.state() != process::State::running || !session.control()) return state_error();
    const protocol::FrameView eos{{Type::end_of_stream, session.epoch(), expected.count, 0}, {}};
    auto step = data.send_batch(std::span(&eos, 1), d);
    if (!step) return step.error();
    step = data.shutdown_send(d);
    if (!step) return step.error();
    auto frame = session.control()->receive(d);
    if (!frame) return frame.error();
    if (frame.value().fields.type == Type::error) return decode_peer_error(frame.value().payload);
    if (frame.value().fields.type != Type::feedback || frame.value().fields.epoch != session.epoch())
        return invalid("expected final FEEDBACK");
    auto received = decode_feedback(frame.value().payload);
    if (!received) return received.error();
    if (received.value() != expected) return invalid("consumer count or checksum mismatch");
    data.close();
    step = session.shutdown(d);
    if (!step) return step.error();
    return received.value();
}
core::Result<MeasurementReport> finish_measured(process::ProducerSession& session, transport::ITransport& data,
    Digest expected,std::uint64_t payload_bytes,process::Deadline d) {
    if (session.state()!=process::State::running||!session.control()) return state_error();
    const protocol::FrameView eos{{Type::end_of_stream,session.epoch(),expected.count,0},{}};
    auto step=data.send_batch(std::span(&eos,1),d); if(!step) return step.error();
    step=data.shutdown_send(d); if(!step) return step.error();
    auto frame=session.control()->receive(d); if(!frame) return frame.error();
    if(frame.value().fields.type==Type::error) return decode_peer_error(frame.value().payload);
    if(frame.value().fields.type!=Type::feedback||frame.value().fields.epoch!=session.epoch()) return invalid("expected measured FEEDBACK");
    auto report=decode_measurement(frame.value().payload); if(!report) return report.error();
    if(report.value().count!=expected.count||report.value().checksum!=expected.checksum||report.value().payload_bytes!=payload_bytes)
        return invalid("measured consumer count, bytes or checksum mismatch");
    return report.value(); // caller samples producer and then performs shutdown
}
core::Result<void> consume_session(process::ConsumerSession& session, const memory::Budget& budget,
    process::Deadline d) {
    if (session.state() != process::State::ready || !session.control()) return state_error();
    auto frame = session.control()->receive(d);
    if (!frame) return frame.error();
    if (frame.value().fields.type == Type::shutdown)
        return session.acknowledge_shutdown(frame.value(), d); // preserve M04 zero-data behavior
    if (frame.value().fields.type != Type::data_offer || frame.value().fields.epoch != initial_epoch)
        return invalid("expected initial DATA_OFFER or SHUTDOWN");
    std::optional<MeasurementConfig> measured;
    auto offered=frame.value().payload;
    if(offered.size()!=transport::OfferBytes{}.size()) {
        auto config=decode_measured_config(offered); if(!config) return config.error();
        measured=config.value();
        // Producer owns overall run deadline; consumer gets a separately bounded
        // allowance from offer arrival, permitting --timeout-s above the legacy 120s.
        d=process::after(std::chrono::seconds(static_cast<std::int64_t>(measured->timeout_s)));
    }
    auto offer=transport::decode_offer(offered.first(12));
    if(!offer) return offer.error();
    auto data = transport::connect(offer.value(), session.identity(), initial_epoch, budget, d);
    if (!data) return data.error();
    if(measured&&measured->iocp) {auto enabled=data.value()->enable_iocp();if(!enabled) return enabled.error();}
    // Control receive borrows storage; copy before another control operation.
    std::array<std::uint8_t,MeasuredOffer{}.size()> echo{};
    std::copy(offered.begin(),offered.end(),echo.begin());
    auto step = session.control()->send(Type::data_ready, initial_epoch, std::span(echo).first(offered.size()), d);
    if (!step) return step.error();
    step = session.mark_running();
    if (!step) return step.error();
    Digest digest;
    protocol::DataOrder order;
    telemetry::Histogram hist,interval;
    LogSummary logs;
    telemetry::ProcessMeter meter;
    MeasurementReport report;
    EpochCounters counters; counters.baseline=data.value()->stats();
    if(measured) { step=meter.sample(budget); if(!step) return step.error(); }
    for (;;) {
        frame = data.value()->receive(d);
        if (!frame) return frame.error();
        auto& f = frame.value();
        if(f.fields.epoch!=session.epoch())return invalid("wrong committed epoch");
        if(f.fields.type==Type::migration_mark) {
            if(!measured||!measured->migration||!f.payload.empty()||f.fields.enqueue_qpc||f.fields.sequence!=order.last())return invalid("unexpected migration rendezvous");
            step=migrate_consumer(session,data.value(),budget,counters,order.last(),d);if(!step)return step.error();
            continue;
        }
        if (f.fields.type == Type::end_of_stream) {
            if (!f.payload.empty() || f.fields.sequence != order.last() || digest.count != order.last())
                return invalid("EOS boundary mismatch");
            break;
        }
        if (f.fields.type == Type::sample_mark) {
            const auto sample=interval.summary();
            if(!measured||!measured->interval_feedback||!f.payload.empty()||f.fields.enqueue_qpc||f.fields.sequence!=order.last()||!sample.count)
                return invalid("unexpected interval sample marker");
            const auto bytes=encode_interval({digest.count,sample.count,sample.p99});
            step=session.control()->send(Type::feedback,session.epoch(),bytes,d);if(!step)return step.error();
            interval=telemetry::Histogram{};continue;
        }
        if (f.fields.type != Type::data) return invalid("unexpected data-plane type before EOS");
        step = order.accept(f.fields, session.epoch());
        if (!step) return step.error();
        digest.add(f.fields.sequence, f.payload);
        if(measured) {
            if(digest.count>measured->messages||f.payload.empty()||!f.fields.enqueue_qpc||
                f.fields.enqueue_qpc>std::uint64_t((std::numeric_limits<core::QpcTicks>::max)()))
                return invalid("measured data count, payload or timestamp invalid");
            if(measured->consumer_delay_us) {
                auto target=qpc_add_ns(core::QpcClock::now(),static_cast<std::int64_t>(measured->consumer_delay_us*1000));
                if(!target) return target.error();
                step=wait_until_qpc(target.value(),d); if(!step) return step.error();
            }
            if(measured->log_records)logs.add(f.payload);
            const auto ticks=core::elapsed_ticks(static_cast<core::QpcTicks>(f.fields.enqueue_qpc),core::QpcClock::now());
            if(!ticks||*ticks<0) return invalid("negative or invalid cross-process latency");
            const auto ns=core::ticks_to_nanoseconds(*ticks);
            if(!ns||!hist.add(static_cast<std::uint64_t>(*ns))) return invalid("latency outside histogram range");
            if(measured->interval_feedback&&!interval.add(static_cast<std::uint64_t>(*ns)))return invalid("interval latency outside histogram range");
            if(measured->deadline_us&&static_cast<std::uint64_t>(*ns)>measured->deadline_us*1000) ++report.deadline_misses;
            report.payload_bytes+=f.payload.size();
            if(digest.count%1024==0) { step=meter.sample(budget); if(!step) return step.error(); }
        }
    }
    if(measured) {
        if(!digest.count||(!measured->variable_count&&digest.count!=measured->messages)) return invalid("measured EOS before expected count");
        step=meter.sample(budget); if(!step) return step.error();
        report.count=digest.count;report.checksum=digest.checksum;report.latency=hist.summary();
        report.process=meter.stats();report.counters=counters.total(*data.value());
        const auto feedback=encode_measurement(report);
        step=session.control()->send(Type::feedback,session.epoch(),feedback,d);
        if(!step)return step.error();
        if(measured->log_records) {
            const auto summary=encode_log_summary(logs);step=session.control()->send(Type::feedback,session.epoch(),summary,d);
        }
    } else {
        const auto feedback=encode_feedback(digest);
        step=session.control()->send(Type::feedback,session.epoch(),feedback,d);
    }
    if (!step) return step.error();
    // Keep transport open until producer has received feedback. The TCP FIN and
    // SHM closed flag may race with delivery of the final frame, which is fine.
    step = session.await_shutdown(d);
    data.value()->close();
    return step;
}
}
