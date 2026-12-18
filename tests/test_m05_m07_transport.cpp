#include "test_framework.hpp"
#include "kernivex/runtime/data_session.hpp"
#include "kernivex/core/socket.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <future>
#include <thread>
#include <vector>

using namespace kernivex;
using namespace std::chrono_literals;
using namespace kernivex::transport;
namespace {
template<class T> T take(core::Result<T> r) {
    if (!r) throw testing::TestFailure(r.error().to_string());
    return std::move(r).value();
}
void check(core::Result<void> r) { if (!r) throw testing::TestFailure(r.error().to_string()); }
void error_code(const auto& r, int code) {
    KX_CHECK(!r);
    KX_CHECK_MSG(r.error().exit_code() == code, r.error().to_string());
}
std::unique_ptr<process::ProducerSession> start(const memory::Budget& budget) {
    return take(process::ProducerSession::start(take(process::sibling_executable(L"kernivex_consumer.exe")),
        budget, process::after(process::startup_timeout)));
}
// fixed_payload != 0 sends every frame with that payload size (large-batch gather stress).
void transfer(Kind kind, std::uint64_t count, std::uint32_t slots = default_slots, std::size_t fixed_payload = 0) {
    memory::Budget budget;
    auto session = start(budget);
    const auto deadline = process::after(120s);
    auto endpoint = take(runtime::begin_data(*session, kind, budget, deadline, slots));
    KX_CHECK(session->state() == process::State::running);
    // Independent deterministic payloads; cover zero, small, and max frame.
    // Reuse a bounded batch pool, not a vector of every message in the run.
    constexpr std::size_t batch_size = 64;
    memory::BufferPool payload_pool(budget, batch_size);
    std::array<memory::BufferLease, batch_size> leases;
    std::array<protocol::FrameView, batch_size> frames{};
    for (auto& lease : leases) KX_CHECK(payload_pool.acquire(lease) == memory::Flow::ok);
    runtime::Digest digest;
    for (std::uint64_t first = 1; first <= count;) {
        const auto batch = static_cast<std::size_t>((std::min)(std::uint64_t(batch_size), count-first+1));
        for (std::size_t i = 0; i < batch; ++i) {
            const auto seq = first+i;
            const auto size = fixed_payload ? fixed_payload : seq%1024==0 ? protocol::max_payload : seq%97;
            auto bytes = leases[i].storage().first(static_cast<std::size_t>(size));
            for (std::size_t k = 0; k < bytes.size(); ++k) bytes[k] = static_cast<std::uint8_t>(seq*17+k*31);
            frames[i] = {{protocol::Type::data, 1, seq, 0}, bytes};
            digest.add(seq, bytes);
        }
        check(endpoint->send_batch(std::span(frames).first(batch), deadline));
        first += batch;
    }
    KX_CHECK(digest.count == count);
    KX_CHECK(take(runtime::finish_data(*session, *endpoint, digest, deadline)) == digest);
    KX_CHECK(session->state() == process::State::closed);
    KX_CHECK(endpoint->stats().submissions > 0);
    KX_CHECK(endpoint->stats().late_wakeups == 0);
    endpoint.reset(); session.reset();
    for (auto& lease : leases) lease.reset();
    KX_CHECK(budget.usage().current == batch_size*protocol::max_frame);
    KX_CHECK(budget.usage().peak <= budget.usage().limit);
}
struct Pair {
    memory::Budget budget;
    process::Identity identity = take(process::new_identity());
    std::unique_ptr<ITransport> sender, receiver;
    explicit Pair(Kind kind, std::uint32_t slots = 2) {
        sender = take(transport::listen(kind, identity.id, 1, budget, slots));
        receiver = take(transport::connect(sender->offer(), identity, 1, budget, process::after(5s)));
        check(sender->accept(::GetCurrentProcessId(), nullptr, identity.token, process::after(5s)));
    }
};
protocol::FrameView frame(std::uint64_t seq, std::span<const std::uint8_t> bytes = {}) {
    return {{protocol::Type::data, 1, seq, 0}, bytes};
}
void send(ITransport& endpoint, const protocol::FrameView& f, process::Deadline d) {
    check(endpoint.send_batch(std::span(&f,1), d));
}
std::wstring pipe_name(const process::SessionId& id) { return L"\\\\.\\pipe\\kernivex-" + process::id_hex(id) + L"-data-1"; }
// Local direct raw pipe test peer. Only small writes fit its buffer; never used
// in production. Named-pipe stream receiver is the actual production class.
struct RawPipe {
    memory::Budget budget;
    process::Identity identity = take(process::new_identity());
    core::UniqueHandle server;
    std::unique_ptr<ITransport> receiver;
    RawPipe() {
        auto security = take(process::CurrentUserSecurity::create());
        auto sa = security.attributes();
        server.reset(::CreateNamedPipeW(pipe_name(identity.id).c_str(),
            PIPE_ACCESS_DUPLEX | FILE_FLAG_FIRST_PIPE_INSTANCE,
            PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
            1, 16384, 16384, 0, &sa));
        KX_CHECK(server);
        receiver = take(transport::connect({Kind::pipe,0,0}, identity, 1, budget, process::after(2s)));
        if (!::ConnectNamedPipe(server.get(), nullptr)) KX_CHECK(::GetLastError() == ERROR_PIPE_CONNECTED);
    }
    void write(std::span<const std::uint8_t> bytes) {
        DWORD n = 0;
        KX_CHECK(::WriteFile(server.get(), bytes.data(), static_cast<DWORD>(bytes.size()), &n, nullptr));
        KX_CHECK(n == bytes.size());
    }
};
}
KX_TEST(m05_offer_and_feedback_contract) {
    for (auto o : {Offer{Kind::pipe,0,0}, Offer{Kind::socket,12345,0}, Offer{Kind::shm,0,64}}) {
        auto b = take(encode_offer(o));
        KX_CHECK(take(decode_offer(b)) == o);
        b[2] = 1; error_code(decode_offer(b), exit_code::kIntegrityFailure);
    }
    KX_CHECK(!encode_offer({Kind::socket,0,0}));
    KX_CHECK(!encode_offer({Kind::shm,0,3}));
    KX_CHECK(!encode_offer({Kind::pipe,1,0}));
    KX_CHECK(!decode_offer(std::array<std::uint8_t, 1>{}));
    runtime::Digest d; d.add(1, {}); d.add(2, {});
    KX_CHECK(take(runtime::decode_feedback(runtime::encode_feedback(d))) == d);
    KX_CHECK(!runtime::decode_feedback(std::array<std::uint8_t, 1>{}));
    for (auto t : {protocol::Type::data_offer, protocol::Type::data_ready}) {
        std::array<std::uint8_t, protocol::header_size> wire{};
        KX_CHECK(protocol::encode(protocol::Channel::control, {t,1,1,0}, {}, wire));
        KX_CHECK(protocol::decode(protocol::Channel::control, wire));
        KX_CHECK(!protocol::decode(protocol::Channel::data, wire));
    }
}
KX_TEST(m05_pipe_integrity_100k) { transfer(Kind::pipe,100000); }
KX_TEST(m05_pipe_first_instance_and_pid) {
    memory::Budget b;
    auto id = take(process::new_identity());
    auto sender = take(transport::listen(Kind::pipe,id.id,1,b));
    KX_CHECK(!transport::listen(Kind::pipe,id.id,1,b));
    auto receiver = take(transport::connect(sender->offer(),id,1,b,process::after(2s)));
    error_code(sender->accept(::GetCurrentProcessId()+1,nullptr,id.token,process::after(2s)),exit_code::kIntegrityFailure);
    sender.reset(); receiver.reset();
    KX_CHECK(b.usage().current == 0);
}
KX_TEST(m05_pipe_accept_and_read_timeout) {
    memory::Budget b; auto id = take(process::new_identity());
    auto sender = take(transport::listen(Kind::pipe,id.id,1,b));
    error_code(sender->accept(::GetCurrentProcessId(),nullptr,id.token,process::after(60ms)),exit_code::kTimeout);
    sender.reset(); KX_CHECK(b.usage().current == 0);
    Pair p(Kind::pipe);
    error_code(p.receiver->receive(process::after(60ms)),exit_code::kTimeout);
    KX_CHECK(!p.receiver->receive(process::after(1s)));
}
KX_TEST(m05_pipe_fragmentation_and_corruption) {
    RawPipe p;
    std::array<std::uint8_t, 99> payload{};
    std::fill(payload.begin(),payload.end(),std::uint8_t{0x39});
    std::array<std::uint8_t, protocol::header_size + 99> wire{};
    KX_CHECK(protocol::encode(protocol::Channel::data, {protocol::Type::data,1,1,0},payload,wire));
    // Separate writes cross every header boundary and split payload.
    for (std::size_t i=0;i<wire.size();i+=3) p.write(std::span(wire).subspan(i,(std::min)(std::size_t{3},wire.size()-i)));
    auto received = take(p.receiver->receive(process::after(2s)));
    KX_CHECK(received.fields.sequence == 1 && std::equal(payload.begin(),payload.end(),received.payload.begin(),received.payload.end()));
    wire.back() ^= 1; p.write(wire);
    error_code(p.receiver->receive(process::after(2s)),exit_code::kIntegrityFailure);
}
KX_TEST(m05_pipe_reject_truncated_stream) {
    RawPipe p;
    std::array<std::uint8_t, protocol::header_size+10> wire{};
    KX_CHECK(protocol::encode(protocol::Channel::data,{protocol::Type::data,1,1,0},std::span<const std::uint8_t>(wire).last(10),wire));
    p.write(std::span(wire).first(protocol::header_size+1));
    p.server.reset();
    KX_CHECK(!p.receiver->receive(process::after(2s)));
}
KX_TEST(m06_socket_integrity_100k) { transfer(Kind::socket,100000); }
// Scatter/gather send of large batches: 64 max-size frames = about 1 MiB per
// send_batch, which forces partial WSASend results and WSAEWOULDBLOCK waits.
// Payload integrity is checked end to end by the consumer digest.
KX_TEST(m06_socket_gather_large_batches) { transfer(Kind::socket,1500,default_slots,protocol::max_payload); }
KX_TEST(m06_socket_wrong_token) {
    memory::Budget b;
    auto id = take(process::new_identity());
    auto sender = take(transport::listen(Kind::socket,id.id,1,b));
    auto wrong = id; wrong.token[0] ^= 1;
    auto receiver = take(transport::connect(sender->offer(),wrong,1,b,process::after(2s)));
    error_code(sender->accept(::GetCurrentProcessId(),nullptr,id.token,process::after(2s)),exit_code::kIntegrityFailure);
    receiver.reset(); sender.reset(); KX_CHECK(b.usage().current == 0);
}
KX_TEST(m06_socket_listener_closed) {
    Pair p(Kind::socket);
    KX_CHECK(p.sender->offer().port != 0);
    KX_CHECK(!transport::connect(p.sender->offer(),p.identity,1,p.budget,process::after(1s)));
    send(*p.sender, frame(1),process::after(2s));
    KX_CHECK(take(p.receiver->receive(process::after(2s))).fields.sequence == 1);
}
KX_TEST(m06_socket_disconnect_and_timeout) {
    { Pair p(Kind::socket); error_code(p.receiver->receive(process::after(60ms)),exit_code::kTimeout); }
    { Pair p(Kind::socket); p.sender->close();
      error_code(p.receiver->receive(process::after(2s)),exit_code::kRuntimeError); }
}
KX_TEST(m07_shm_integrity_100k) { transfer(Kind::shm,100000,8); }
KX_TEST(m07_shm_wrap_full_and_timeout) {
    Pair p(Kind::shm,2);
    auto d = process::after(5s);
    for (std::uint64_t i=1;i<=32;++i) {
        send(*p.sender,frame(i),d);
        KX_CHECK(take(p.receiver->receive(d)).fields.sequence==i);
    }
    send(*p.sender,frame(33),d); send(*p.sender,frame(34),d);
    auto last = frame(35);
    error_code(p.sender->send_batch(std::span(&last,1),process::after(60ms)),exit_code::kTimeout);
    // The endpoint fails closed, but published slots can still be drained.
    KX_CHECK(take(p.receiver->receive(d)).fields.sequence==33);
    KX_CHECK(take(p.receiver->receive(d)).fields.sequence==34);
    KX_CHECK(!p.receiver->receive(d));
}
KX_TEST(m07_shm_budget_collision_and_layout) {
    auto id = take(process::new_identity());
    memory::Budget tiny(4096);
    KX_CHECK(!transport::listen(Kind::shm,id.id,1,tiny,2));
    KX_CHECK(tiny.usage().current==0);
    memory::Budget b;
    auto sender = take(transport::listen(Kind::shm,id.id,1,b,4));
    KX_CHECK(!transport::listen(Kind::shm,id.id,1,b,4));
    // Map a smaller view of the same mapping; its declared geometry cannot match.
    error_code(transport::connect({Kind::shm,0,2},id,1,b,process::after(2s)),exit_code::kIntegrityFailure);
    auto receiver = take(transport::connect(sender->offer(),id,1,b,process::after(2s)));
    check(sender->accept(::GetCurrentProcessId(),nullptr,id.token,process::after(2s)));
    sender.reset(); receiver.reset(); KX_CHECK(b.usage().current==0);
}
KX_TEST(m07_shm_sleep_wakeup_stress) {
    Pair p(Kind::shm,2);
    const auto d = process::after(30s);
    constexpr std::uint64_t total=20000;
    auto reader = std::async(std::launch::async,[&] {
        for (std::uint64_t i=1;i<=total;++i) {
            auto f = take(p.receiver->receive(d));
            KX_CHECK(f.fields.sequence==i);
            // Vary the interleaving and force the producer to wait for space.
            if (i%997==0) std::this_thread::sleep_for(1ms);
        }
    });
    try {
        for (std::uint64_t i=1;i<=total;++i) {
            send(*p.sender,frame(i),d);
            if (i%991==0) std::this_thread::sleep_for(1ms);
        }
        reader.get();
    } catch (...) {
        p.sender->close(); // wake reader on every producer failure
        if (reader.valid()) reader.wait();
        throw;
    }
    KX_CHECK(p.receiver->stats().late_wakeups==0 && p.sender->stats().late_wakeups==0);
    KX_CHECK(p.receiver->stats().wakeups + p.sender->stats().wakeups > 0);
}
KX_TEST(m07_shm_detect_owned_child_exit) {
    memory::Budget b;
    auto session = start(b);
    auto sender = take(runtime::begin_data(*session,Kind::shm,b,process::after(5s),2));
    KX_CHECK(::TerminateProcess(session->child_handle(),42));
    KX_CHECK(::WaitForSingleObject(session->child_handle(),2000)==WAIT_OBJECT_0);
    auto f=frame(1);
    error_code(sender->send_batch(std::span(&f,1),process::after(2s)),exit_code::kRuntimeError);
    sender.reset(); check(session->abort()); KX_CHECK(b.usage().current==0);
}

// One million total cross-thread handoffs, covering every notification policy
// with a batch four times larger than the ring. Separate-process coverage is
// provided by m09_real_notification_modes and the existing M07 100k test.
KX_TEST(m09_shm_notification_million_handoffs) {
    for(auto mode:{Notify::per_message,Notify::per_batch,Notify::sleep_flag,Notify::grouped}) {
        Pair p(Kind::shm,8);
        check(p.sender->set_notification(mode));
        const auto d=process::after(45s);
        constexpr std::uint64_t total=250000;
        auto reader=std::async(std::launch::async,[&] {
            for(std::uint64_t i=1;i<=total;++i) {
                auto f=take(p.receiver->receive(d));KX_CHECK(f.fields.sequence==i);
                if(i%8191==0) std::this_thread::sleep_for(1ms);
            }
        });
        try {
            std::array<protocol::FrameView,32> frames{};
            for(std::uint64_t first=1;first<=total;) {
                const auto count=static_cast<std::size_t>((std::min)(std::uint64_t(frames.size()),total-first+1));
                for(std::size_t i=0;i<count;++i) frames[i]=frame(first+i);
                check(p.sender->send_batch(std::span(frames).first(count),d));first+=count;
                if(first%8192==1) std::this_thread::sleep_for(1ms);
            }
            reader.get();
        } catch(...) {p.sender->close();if(reader.valid()) reader.wait();throw;}
        KX_CHECK(p.sender->stats().submissions==total&&p.receiver->stats().submissions==total);
        if(mode==Notify::per_message) KX_CHECK(p.sender->stats().notifications==total);
        if(mode==Notify::per_batch) KX_CHECK(p.sender->stats().notifications<total);
        KX_CHECK(p.sender->stats().late_wakeups==0&&p.receiver->stats().late_wakeups==0);
    }
}
