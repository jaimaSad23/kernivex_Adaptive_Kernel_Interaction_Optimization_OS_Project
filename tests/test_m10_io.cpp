#include "test_framework.hpp"
#include "kernivex/io/file_reader.hpp"
#include "kernivex/runtime/benchmark.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <vector>

using namespace kernivex;
using namespace std::chrono_literals;
namespace {
template<class T> T take(core::Result<T> r) {if(!r) throw testing::TestFailure(r.error().to_string());return std::move(r).value();}
void check(core::Result<void> r) {if(!r) throw testing::TestFailure(r.error().to_string());}
// Create a private temporary disk file using Win32. A test fixture only;
// file-reader implementation itself has no dependence on synthetic input.
struct Fixture {
    std::filesystem::path path;
    std::vector<std::uint8_t> expected;
    explicit Fixture(std::size_t size):expected(size) {
        auto identity=take(process::new_identity());
        path=std::filesystem::temp_directory_path()/(L"kernivex-m10-"+process::id_hex(identity.id)+L".tmp");
        auto security=take(process::CurrentUserSecurity::create());auto sa=security.attributes();
        core::UniqueHandle file(::CreateFileW(path.c_str(),GENERIC_WRITE,0,&sa,CREATE_NEW,FILE_ATTRIBUTE_TEMPORARY,nullptr));
        KX_CHECK(file);
        for(std::size_t i=0;i<size;++i) expected[i]=static_cast<std::uint8_t>(i*19+i/101);
        if(size) {DWORD n=0;KX_CHECK(::WriteFile(file.get(),expected.data(),static_cast<DWORD>(size),&n,nullptr));KX_CHECK(n==size);}
    }
    ~Fixture(){if(!path.empty()) (void)::DeleteFileW(path.c_str());}
};
void read_all(io::FileReader& reader,const Fixture& f,std::uint32_t depth,bool adaptive=false) {
    const auto d=process::after(20s);std::size_t offset=0;
    for(;;) {
        auto part=take(adaptive?reader.read_next_adaptive(d):reader.read_next(depth,d));
        if(part.empty()) break;
        KX_CHECK(offset+part.size()<=f.expected.size());
        KX_CHECK(std::equal(part.begin(),part.end(),f.expected.begin()+static_cast<std::ptrdiff_t>(offset)));
        offset+=part.size();
    }
    KX_CHECK(offset==f.expected.size());KX_CHECK(reader.stats().bytes==offset);
    KX_CHECK(take(reader.read_next(1,d)).empty());
}
void bench(transport::Kind kind) {
    runtime::BenchConfig c;c.kind=kind;c.mode=runtime::Mode::fixed;c.batch=16;c.measurement.messages=4096;c.size=512;c.measurement.timeout_s=20;
    auto sync=take(runtime::run_benchmark(c));c.measurement.iocp=true;
    auto async=take(runtime::run_benchmark(c));
    KX_CHECK(async.consumer.count==c.measurement.messages);KX_CHECK(sync.consumer.checksum==async.consumer.checksum);
    KX_CHECK(sync.consumer.payload_bytes==async.consumer.payload_bytes);
    KX_CHECK(async.producer_counters.completions>0&&async.consumer.counters.completions>0);
    KX_CHECK(async.producer_counters.completion_queries>=async.producer_counters.completions);
    KX_CHECK(async.consumer.counters.completion_queries>=async.consumer.counters.completions);
    KX_CHECK(async.producer_counters.reset_calls==0&&async.consumer.counters.reset_calls==0);
    KX_CHECK(runtime::bench_json(c,async).find("\"exec\":\"iocp\"")!=std::string::npos);
}
}
KX_TEST(m10_pipe_iocp_benchmark) {bench(transport::Kind::pipe);}
KX_TEST(m10_socket_iocp_benchmark) {bench(transport::Kind::socket);}
KX_TEST(m10_iocp_cancel_retires_pending_read) {
    auto id=take(process::new_identity());auto security=take(process::CurrentUserSecurity::create());auto sa=security.attributes();
    const auto name=L"\\\\.\\pipe\\kernivex-m10-"+process::id_hex(id.id);
    core::UniqueHandle server(::CreateNamedPipeW(name.c_str(),PIPE_ACCESS_DUPLEX|FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_BYTE|PIPE_READMODE_BYTE|PIPE_WAIT|PIPE_REJECT_REMOTE_CLIENTS,1,16384,16384,0,&sa));
    KX_CHECK(server);
    core::UniqueHandle client(::CreateFileW(name.c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_EXISTING,FILE_FLAG_OVERLAPPED,nullptr));
    KX_CHECK(client);if(!::ConnectNamedPipe(server.get(),nullptr)) KX_CHECK(::GetLastError()==ERROR_PIPE_CONNECTED);
    io::CompletionPort port;check(port.attach(client.get()));KX_CHECK(!port.attach(client.get()));
    std::array<std::uint8_t,64> buffer{};
    io::Request request{buffer};transport::Stats s;
    auto timed=port.run(std::span(&request,1),s,process::after(70ms));
    KX_CHECK(!timed);KX_CHECK(timed.error().exit_code()==exit_code::kTimeout);
    KX_CHECK(request.submitted&&request.cancel_requested&&request.retired);
    KX_CHECK(request.completion_error==ERROR_OPERATION_ABORTED);KX_CHECK(s.cancel_calls==1);
    // Reuse same storage only after retirement. No stale completion packet.
    const std::array<std::uint8_t,4> expected{1,9,3,7};DWORD n=0;
    KX_CHECK(::WriteFile(server.get(),expected.data(),4,&n,nullptr)&&n==4);
    request.input=std::span(buffer).first(4);check(port.run(std::span(&request,1),s,process::after(2s)));
    KX_CHECK(request.submitted&&request.retired&&!request.cancel_requested&&request.transferred==4);
    KX_CHECK(std::equal(expected.begin(),expected.end(),buffer.begin()));
}
KX_TEST(m10_file_depth_and_order) {
    Fixture f(19*protocol::max_frame+333);memory::Budget b;
    for(auto depth:{1u,2u,4u,8u,16u}) {
        auto reader=take(io::FileReader::open(f.path,b,io::FileBackend::iocp,16));
        read_all(*reader,f,depth);const auto& s=reader->stats();
        KX_CHECK(s.largest_group==depth&&s.read_operations==20&&s.iocp.completions==20);
        KX_CHECK(s.iocp.submissions==20&&!s.ring_active&&!s.fallback_count);
        KX_CHECK(b.usage().current==16*protocol::max_frame);reader.reset();KX_CHECK(b.usage().current==0);
    }
}
// Multi-read file groups retire through GetQueuedCompletionStatusEx: one
// retrieval call may dequeue several completion packets, so the number of
// queries is at least one and never exceeds the number of completions.
KX_TEST(m10_file_batched_completion_retrieval) {
    Fixture f(48*protocol::max_frame+17);memory::Budget b;
    auto reader=take(io::FileReader::open(f.path,b,io::FileBackend::iocp,16));
    read_all(*reader,f,16);const auto& s=reader->stats();
    KX_CHECK(s.largest_group==16&&s.read_operations==49&&s.iocp.completions==49);
    KX_CHECK(s.iocp.completion_queries>=1&&s.iocp.completion_queries<=s.iocp.completions);
    KX_CHECK(s.iocp.wakeups>=1&&s.iocp.wakeups<=s.iocp.completions);
    KX_CHECK(!s.ring_active&&!s.fallback_count);
}
KX_TEST(m10_file_empty_and_budget) {
    Fixture f(0);memory::Budget b;
    KX_CHECK(!io::FileReader::open(f.path,b,io::FileBackend::iocp,0));
    KX_CHECK(!io::FileReader::open(f.path,b,io::FileBackend::iocp,17));
    memory::Budget small(protocol::max_frame-1);KX_CHECK(!io::FileReader::open(f.path,small,io::FileBackend::iocp,1));
    auto reader=take(io::FileReader::open(f.path,b,io::FileBackend::iocp,4));
    KX_CHECK(!reader->read_next(5,process::after(1s)));read_all(*reader,f,4);
    KX_CHECK(reader->stats().read_operations==0);reader.reset();KX_CHECK(b.usage().current==0);
}
KX_TEST(m10_file_invalid_requests) {
    Fixture f(2*protocol::max_frame);memory::Budget b;
    core::UniqueHandle file(::CreateFileW(f.path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_OVERLAPPED,nullptr));KX_CHECK(file);
    io::CompletionPort port;check(port.attach(file.get()));transport::Stats stats;
    std::array<std::uint8_t,32> a{},c{};
    std::array<io::Request,2> overlap{{{a,{},0},{c,{},8}}};
    KX_CHECK(!port.run(overlap,stats,process::after(2s)));KX_CHECK(stats.submissions==0);
    overlap[1].offset=64;overlap[1].input=a;
    KX_CHECK(!port.run(overlap,stats,process::after(2s)));KX_CHECK(stats.submissions==0);
    io::Request expired{a};auto r=port.run(std::span(&expired,1),stats,process::after(0ms));
    KX_CHECK(!r&&r.error().exit_code()==exit_code::kTimeout);KX_CHECK(!expired.submitted);
}
KX_TEST(m10_measurement_execution_wire) {
    runtime::MeasurementConfig c{100,1000,0,120,true};
    auto b=take(runtime::encode_measured_offer({transport::Kind::pipe,0,0},c));
    KX_CHECK(take(runtime::decode_measured_config(b))==c);
    b.back()=1;KX_CHECK(!runtime::decode_measured_config(b));b.back()=0;
    b[12]=1;auto legacy=take(runtime::decode_measured_config(std::span(b).first(52)));
    c.iocp=false;KX_CHECK(legacy==c);c.iocp=true;
    KX_CHECK(!runtime::encode_measured_offer({transport::Kind::shm,0,64},c));
}
KX_TEST(m10b_ring_group_or_fallback) {
    Fixture f(19*protocol::max_frame+333);memory::Budget b;
    auto r=take(io::FileReader::open(f.path,b,io::FileBackend::prefer_ring,16));
    read_all(*r,f,4);const auto& s=r->stats();KX_CHECK(s.read_operations==20&&s.groups==5);
    if(s.ring_active) {KX_CHECK(s.ring_submit_calls==5&&s.ring_reads_submitted==20&&s.ring_completions==20&&s.fallback_count==0);}
    else {KX_CHECK(s.fallback_count==1&&!s.fallback_reason.empty());KX_CHECK(s.iocp.completions>0);}
    // Report actual capability path, not an unconditional ring success.
    std::printf("File backend: %s; ring submissions=%llu, ring reads=%llu, ring completions=%llu, IOCP completions=%llu, fallback=%llu\n",
        s.ring_active?"ioring":"overlapped_iocp",static_cast<unsigned long long>(s.ring_submit_calls),
        static_cast<unsigned long long>(s.ring_reads_submitted),static_cast<unsigned long long>(s.ring_completions),
        static_cast<unsigned long long>(s.iocp.completions),static_cast<unsigned long long>(s.fallback_count));
    if(!s.fallback_reason.empty()) std::printf("Fallback reason: %s\n",s.fallback_reason.c_str());
    r.reset();KX_CHECK(b.usage().current==0);
}
KX_TEST(m10b_adaptive_file_order_and_limits) {
    Fixture f(128*protocol::max_frame+5);memory::Budget b;
    for(auto backend:{io::FileBackend::iocp,io::FileBackend::prefer_ring}) {
        auto reader=take(io::FileReader::open(f.path,b,backend,8));
        read_all(*reader,f,8,true);KX_CHECK(reader->adaptive_depth()>=1&&reader->adaptive_depth()<=8);
        KX_CHECK(reader->stats().largest_group<=8);
        KX_CHECK(reader->stats().read_operations==129);
    }
}

KX_TEST(m10b_depth_controller) {
    KX_CHECK(io::next_read_depth(1,16,1000000)==2);
    KX_CHECK(io::next_read_depth(16,16,1000000)==16);
    KX_CHECK(io::next_read_depth(8,16,3000000)==8);
    KX_CHECK(io::next_read_depth(8,16,5000000)==4);
    KX_CHECK(io::next_read_depth(1,16,5000000)==1);
}
