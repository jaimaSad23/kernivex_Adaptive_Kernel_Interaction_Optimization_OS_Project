#include "kernivex/runtime/migration.hpp"
#include <algorithm>
#include <limits>
namespace kernivex::runtime {
namespace {
using protocol::Type;
using process::Deadline;
using namespace std::chrono_literals;
core::Error invalid(const char* msg) {return core::Error::kernivex("migration",msg,exit_code::kIntegrityFailure);}
core::Error ambiguous() {return core::Error::kernivex("migration","commit outcome not confirmed; session stopped",exit_code::kMigrationAmbiguous);}
Deadline stage(Deadline d,std::chrono::milliseconds ms) {return (std::min)(d,process::after(ms));}
using Boundary=std::array<std::uint8_t,8>;
Boundary encode_boundary(std::uint64_t n) {
    Boundary b{};for(unsigned i=0;i<8;++i)b[i]=static_cast<std::uint8_t>(n>>(8*i));return b;
}
bool matches(const protocol::FrameView& f,Type t,std::uint32_t epoch,std::span<const std::uint8_t> bytes={}) {
    return f.fields.type==t&&f.fields.epoch==epoch&&f.fields.enqueue_qpc==0&&std::ranges::equal(f.payload,bytes);
}
}
void EpochCounters::retire(const transport::ITransport& old,const transport::ITransport& next) noexcept {
    completed=counter_sum(completed,counter_delta(old.stats(),baseline));baseline=next.stats();
}
transport::Stats EpochCounters::total(const transport::ITransport& current) const noexcept {
    return counter_sum(completed,counter_delta(current.stats(),baseline));
}
core::Result<bool> migrate_producer(process::ProducerSession& s,std::unique_ptr<transport::ITransport>& data,
    const memory::Budget& budget,EpochCounters& counters,transport::Kind target,std::uint64_t boundary,
    transport::Notify notify,Deadline d,MigrationFault fault) {
    if(s.state()!=process::State::running||!data||target==data->offer().kind||s.epoch()==(std::numeric_limits<std::uint32_t>::max)())
        return invalid("invalid migration request");
    const auto e=s.epoch(),next=e+1;auto& ctl=*s.control();
    // Server owns endpoint names/port, exactly as in the initial setup.
    auto created=transport::listen(target,s.identity().id,next,budget);
    if(!created)return false; // No rendezvous/propose sent; old stream untouched.
    auto candidate=std::move(created).value();
    auto offer=transport::encode_offer(candidate->offer());if(!offer)return offer.error();
    const protocol::FrameView mark{{Type::migration_mark,e,boundary,0},{}};
    auto step=data->send_batch(std::span(&mark,1),stage(d,2s));if(!step)return step.error();
    auto rollback=[&]()->core::Result<bool>{
        candidate.reset();
        auto r=ctl.send(Type::abort,next,{},stage(d,500ms));if(!r)return r.error();
        auto ack=ctl.receive(stage(d,500ms));if(!ack)return ack.error();
        if(!matches(ack.value(),Type::abort_ack,next))return invalid("expected ABORT_ACK");
        return false;
    };
    if(fault==MigrationFault::before_prepare)return rollback();
    // Offer + one explicit test-only reject flag. No application data on candidate.
    std::array<std::uint8_t,13> payload{};
    std::copy(offer.value().begin(),offer.value().end(),payload.begin());
    payload[12]=fault==MigrationFault::reject_prepare?1:0;
    step=ctl.send(Type::migrate_propose,next,payload,stage(d,500ms));if(!step)return step.error();
    auto accepted=candidate->accept(s.child_pid(),s.child_handle(),s.identity().token,stage(d,1s));
    auto prepared=ctl.receive(stage(d,1500ms));if(!prepared)return prepared.error();
    if(matches(prepared.value(),Type::migrate_nack,next))return rollback();
    if(!matches(prepared.value(),Type::migrate_prepared,next,offer.value()))return invalid("expected MIGRATE_PREPARED");
    if(!accepted||fault==MigrationFault::after_prepare)return rollback();
    if(target==transport::Kind::shm) {step=candidate->set_notification(notify);if(!step)return rollback();}
    // Explicit producer-ready command prevents the consumer blocking on old
    // transport before an early rollback can arrive on control.
    step=ctl.send(Type::migrate_prepared,next,{},stage(d,500ms));if(!step)return step.error();
    const protocol::FrameView drain{{Type::drain_mark,e,boundary,0},{}};
    step=data->send_batch(std::span(&drain,1),stage(d,2s));if(!step)return step.error();
    const auto b=encode_boundary(boundary);
    auto drained=ctl.receive(stage(d,2s));if(!drained)return drained.error();
    if(!matches(drained.value(),Type::drained,e,b))return invalid("wrong DRAINED boundary");
    if(fault==MigrationFault::after_drain)return rollback();
    const std::array<std::uint8_t,1> drop{1};
    const auto commit_payload=fault==MigrationFault::drop_commit_ack?std::span<const std::uint8_t>(drop):std::span<const std::uint8_t>{};
    // Once COMMIT is attempted the result is ambiguous unless ACK is validated.
    step=ctl.send(Type::commit,next,commit_payload,stage(d,1s));if(!step)return ambiguous();
    auto ack=ctl.receive(stage(d,1s));if(!ack||!matches(ack.value(),Type::commit_ack,next))return ambiguous();
    counters.retire(*data,*candidate);
    data=std::move(candidate);s.commit_epoch(next);
    return true;
}
core::Result<void> migrate_consumer(process::ConsumerSession& s,std::unique_ptr<transport::ITransport>& data,
    const memory::Budget& budget,EpochCounters& counters,std::uint64_t boundary,Deadline d) {
    if(s.epoch()==(std::numeric_limits<std::uint32_t>::max)())return invalid("epoch exhausted");
    const auto e=s.epoch(),next=e+1;auto& ctl=*s.control();
    std::unique_ptr<transport::ITransport> candidate;
    auto rollback=[&]()->core::Result<void>{
        candidate.reset();return ctl.send(Type::abort_ack,next,{},stage(d,500ms));
    };
    auto f=ctl.receive(stage(d,2s));if(!f)return f.error();
    if(matches(f.value(),Type::abort,next))return rollback();
    if(f.value().fields.type!=Type::migrate_propose||f.value().fields.epoch!=next||f.value().payload.size()!=13||
       f.value().fields.enqueue_qpc||f.value().payload[12]>1)return invalid("invalid proposal");
    auto o=transport::decode_offer(f.value().payload.first(12));if(!o||o.value().kind==data->offer().kind)return invalid("bad candidate offer");
    const bool reject=f.value().payload[12]!=0;
    auto offer=transport::encode_offer(o.value());if(!offer)return offer.error();
    if(!reject) {
        auto opened=transport::connect(o.value(),s.identity(),next,budget,stage(d,1s));
        if(opened)candidate=std::move(opened).value();
    }
    auto step=candidate?ctl.send(Type::migrate_prepared,next,offer.value(),stage(d,500ms)):
        ctl.send(Type::migrate_nack,next,{},stage(d,500ms));
    if(!step)return step.error();
    f=ctl.receive(stage(d,3s));if(!f)return f.error();
    if(matches(f.value(),Type::abort,next))return rollback();
    if(!candidate||!matches(f.value(),Type::migrate_prepared,next))return invalid("expected producer ready or ABORT");
    auto drain=data->receive(stage(d,2s));if(!drain)return drain.error();
    if(!matches(drain.value(),Type::drain_mark,e)||drain.value().fields.sequence!=boundary)return invalid("wrong DRAIN_MARK boundary");
    const auto b=encode_boundary(boundary);
    step=ctl.send(Type::drained,e,b,stage(d,500ms));if(!step)return step.error();
    f=ctl.receive(stage(d,2s));if(!f)return ambiguous();
    if(matches(f.value(),Type::abort,next))return rollback();
    const std::array<std::uint8_t,1> drop{1};
    const bool drop_ack=matches(f.value(),Type::commit,next,drop);
    if(!drop_ack&&!matches(f.value(),Type::commit,next))return ambiguous();
    counters.retire(*data,*candidate);data=std::move(candidate);s.commit_epoch(next);
    if(drop_ack){ctl.close();return ambiguous();}
    step=ctl.send(Type::commit_ack,next,{},stage(d,1s));if(!step)return ambiguous();
    return {};
}
}
