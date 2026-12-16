#include "kernivex/io/file_reader.hpp"
#include <algorithm>
#include <array>
#include <vector>
#include <new>
#if __has_include(<ioringapi.h>)
#include <ioringapi.h>
#if defined(NTDDI_WIN10_CO) && NTDDI_VERSION >= NTDDI_WIN10_CO
#define KX_RING_READ 1
#endif
#endif

namespace kernivex::io {
using core::Error;
namespace {
constexpr std::size_t chunk=protocol::max_frame;
Error failure(const char* message) {return Error::kernivex("file reader",message,exit_code::kRuntimeError);}
Error timeout() {return Error::kernivex("file reader","deadline exceeded",exit_code::kTimeout);}
#if defined(KX_RING_READ)
template<class F> F load(const char* name) noexcept {
    for(const auto dll:{L"kernel32.dll",L"kernelbase.dll"}) {
        auto mod=::GetModuleHandleW(dll);
        if(mod) if(auto p=::GetProcAddress(mod,name)) return reinterpret_cast<F>(reinterpret_cast<void*>(p));
    }
    return nullptr;
}
struct Ring {
    decltype(&::QueryIoRingCapabilities) query=load<decltype(query)>("QueryIoRingCapabilities");
    decltype(&::CreateIoRing) create=load<decltype(create)>("CreateIoRing");
    decltype(&::CloseIoRing) close=load<decltype(close)>("CloseIoRing");
    decltype(&::IsIoRingOpSupported) supported=load<decltype(supported)>("IsIoRingOpSupported");
    decltype(&::BuildIoRingReadFile) build=load<decltype(build)>("BuildIoRingReadFile");
    decltype(&::SubmitIoRing) submit=load<decltype(submit)>("SubmitIoRing");
    decltype(&::PopIoRingCompletion) pop=load<decltype(pop)>("PopIoRingCompletion");
    HIORING ring=nullptr;
    ~Ring(){discard();}
    void discard() noexcept {
        // Called only when no submitted reads remain. Built, unsubmitted
        // entries are abandoned by CloseIoRing (never submitted on retry).
        if(ring) {const auto hr=close(ring);if(FAILED(hr)) fatal_unretired("CloseIoRing failed");ring=nullptr;}
    }
    core::Result<void> open(std::uint32_t depth,FileReadStats& stats) {
        if(!query||!create||!close||!supported||!build||!submit||!pop) return failure("I/O Ring exports unavailable");
        IORING_CAPABILITIES caps{};auto hr=query(&caps);
        if(FAILED(hr)) return Error::hresult("QueryIoRingCapabilities",hr);
        if(caps.MaxSubmissionQueueSize<depth||caps.MaxCompletionQueueSize<depth*2) return failure("I/O Ring queue capacity too small");
        IORING_CREATE_FLAGS flags{};flags.Required=IORING_CREATE_REQUIRED_FLAGS_NONE;flags.Advisory=IORING_CREATE_ADVISORY_FLAGS_NONE;
        hr=create(caps.MaxVersion,flags,depth,depth*2,&ring);
        if(FAILED(hr)) {ring=nullptr;return Error::hresult("CreateIoRing",hr);}
        if(!ring||!supported(ring,IORING_OP_READ)) {discard();return failure("I/O Ring READ unavailable");}
        stats.ring_active=true;stats.ring_user_mode_emulation=(caps.FeatureFlags&IORING_FEATURE_UM_EMULATION)!=0;
        return {};
    }
    core::Result<void> read(HANDLE file,std::span<Request> requests,process::Deadline deadline,FileReadStats& stats) {
        if(!process::remaining_ms(deadline)) return timeout();
        for(std::size_t i=0;i<requests.size();++i) {
            const auto& r=requests[i];
            const HRESULT hr=build(ring,IoRingHandleRefFromHandle(file),IoRingBufferRefFromPointer(r.input.data()),
                static_cast<UINT32>(r.input.size()),r.offset,static_cast<UINT_PTR>(i+1),IOSQE_FLAGS_NONE);
            if(FAILED(hr)) {discard();return Error::hresult("BuildIoRingReadFile",hr);}
        }
        UINT32 submitted=0;++stats.ring_submit_calls;
        const HRESULT hr=submit(ring,0,0,&submitted); // nonblocking submission; explicit CQ drain
        // waitOperations=0 means there is no subsequent completion wait.
        if(FAILED(hr)&&submitted==0) {discard();return Error::hresult("SubmitIoRing",hr);}
        // With waitOperations=0, S_OK submits all queued entries. A failure
        // or contradictory count with possible submission is ambiguous.
        if(hr!=S_OK||submitted!=requests.size()) fatal_unretired("ambiguous I/O Ring submission");
        stats.ring_reads_submitted+=submitted;
        std::array<bool,max_depth> seen{};std::size_t collected=0;
        bool malformed=false,timed_out=false;HRESULT completion_error=S_OK;
        const auto hard=deadline+std::chrono::milliseconds(2000);
        // No allocations or exceptions until every submitted read has a CQE.
        // We do not close the ring to cancel it; closing does not prove buffer safety.
        while(collected<submitted) {
            if(!process::remaining_ms(deadline)) timed_out=true;
            if(!process::remaining_ms(hard)) fatal_unretired("I/O Ring completion drain timed out");
            IORING_CQE cqe{};const HRESULT popped=pop(ring,&cqe);
            if(popped==S_FALSE) {::Sleep(1);continue;}
            if(popped!=S_OK) fatal_unretired("PopIoRingCompletion failed");
            const auto tag=cqe.UserData;
            if(tag<1||tag>requests.size()||seen[tag-1]) {malformed=true;continue;}
            seen[tag-1]=true;++collected;++stats.ring_completions;
            if(FAILED(cqe.ResultCode)) completion_error=cqe.ResultCode;
            else if(cqe.Information!=requests[tag-1].input.size()) malformed=true;
        }
        if(timed_out) return timeout();
        if(FAILED(completion_error)) return Error::hresult("I/O Ring read completion",completion_error);
        if(malformed) return failure("I/O Ring completion length or identity mismatch");
        return {};
    }
};
#endif
}
struct FileReader::Impl {
    // Members outlive active operations; run/read never return with outstanding I/O.
    memory::Budget::Reservation reservation;
    std::vector<std::uint8_t> bytes;
    core::UniqueHandle file;
    CompletionPort port;
#if defined(KX_RING_READ)
    Ring ring;
#endif
    FileReadStats stats;
    std::uint64_t size=0,offset=0;
    std::uint32_t limit=1,adaptive=1;
    bool failed=false;
    Impl(memory::Budget::Reservation r,std::uint32_t depth)
        :reservation(std::move(r)),bytes(static_cast<std::size_t>(depth)*chunk),limit(depth){}
    core::Result<void> ensure_port() {return port.attached()?core::Result<void>{}:port.attach(file.get());}
};
FileReader::FileReader(std::unique_ptr<Impl> p):impl_(std::move(p)){}
FileReader::~FileReader()=default;
const FileReadStats& FileReader::stats() const noexcept {return impl_->stats;}
std::uint32_t FileReader::adaptive_depth() const noexcept {return impl_->adaptive;}
core::Result<std::unique_ptr<FileReader>> FileReader::open(const std::filesystem::path& path,
    const memory::Budget& budget,FileBackend backend,std::uint32_t depth) {
    if(depth<1||depth>max_depth||(backend!=FileBackend::iocp&&backend!=FileBackend::prefer_ring)) return failure("invalid file backend or depth");
    auto reserve=budget.reserve(static_cast<std::size_t>(depth)*chunk);
    if(!reserve) return failure("file buffer budget exhausted");
    std::unique_ptr<Impl> p;
    try {p=std::make_unique<Impl>(std::move(*reserve),depth);}catch(const std::bad_alloc&) {return failure("file buffer allocation failed");}
    p->file.reset(::CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_OVERLAPPED|FILE_FLAG_SEQUENTIAL_SCAN,nullptr));
    if(!p->file) return Error::last_win32("CreateFileW(file reader)");
    if(::GetFileType(p->file.get())!=FILE_TYPE_DISK) return failure("regular disk file required");
    LARGE_INTEGER size{};if(!::GetFileSizeEx(p->file.get(),&size)) return Error::last_win32("GetFileSizeEx");
    if(size.QuadPart<0) return failure("invalid file size");
    p->size=static_cast<std::uint64_t>(size.QuadPart);
    if(backend==FileBackend::prefer_ring) {
#if defined(KX_RING_READ)
        auto opened=p->ring.open(depth,p->stats);
        if(!opened) {p->stats.fallback_reason=opened.error().to_string();++p->stats.fallback_count;}
#else
        p->stats.fallback_reason="I/O Ring headers unavailable";++p->stats.fallback_count;
#endif
    }
    if(!p->stats.ring_active) {auto ready=p->ensure_port();if(!ready) return ready.error();}
    return std::unique_ptr<FileReader>(new FileReader(std::move(p)));
}
core::Result<std::span<const std::uint8_t>> FileReader::read_next(std::uint32_t depth,process::Deadline deadline) {
    auto& p=*impl_;
    if(p.failed||!depth||depth>p.limit) return failure("invalid read state or depth");
    if(!process::remaining_ms(deadline)) return timeout();
    if(p.offset==p.size) return std::span<const std::uint8_t>{};
    std::array<Request,max_depth> req{};std::size_t n=0,total=0;
    while(n<depth&&p.offset+total<p.size) {
        auto count=static_cast<std::size_t>((std::min)(std::uint64_t(chunk),p.size-p.offset-total));
        req[n++]={std::span(p.bytes).subspan(total,count),{},p.offset+total};total+=count;
    }
    auto group=std::span(req).first(n);
    bool done=false;
#if defined(KX_RING_READ)
    if(p.stats.ring_active) {
        auto r=p.ring.read(p.file.get(),group,deadline,p.stats);
        if(r) done=true;
        else {
            // Failed before submission or all completions retired. Discard
            // queued entries, never reuse a ring with a partially built group.
            p.ring.discard();p.stats.ring_active=false;
            p.stats.fallback_reason=r.error().to_string();++p.stats.fallback_count;
            if(r.error().exit_code()==exit_code::kTimeout) {p.failed=true;return r.error();}
        }
    }
#endif
    if(!done) {
        auto r=p.ensure_port();if(!r) {p.failed=true;return r.error();}
        r=p.port.run(group,p.stats.iocp,deadline);if(!r) {p.failed=true;return r.error();}
        for(const auto& request:group) if(request.transferred!=request.input.size()) {p.failed=true;return failure("file changed or short read");}
    }
    p.offset+=total;p.stats.bytes+=total;p.stats.read_operations+=n;++p.stats.groups;
    p.stats.largest_group=(std::max)(p.stats.largest_group,static_cast<std::uint32_t>(n));
    return std::span<const std::uint8_t>(p.bytes).first(total);
}
core::Result<std::span<const std::uint8_t>> FileReader::read_next_adaptive(process::Deadline deadline) {
    const auto start=std::chrono::steady_clock::now();
    auto r=read_next(impl_->adaptive,deadline);
    if(r&&!r.value().empty()) {
        const auto elapsed=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-start).count();
        impl_->adaptive=next_read_depth(impl_->adaptive,impl_->limit,static_cast<std::uint64_t>(elapsed));
    }
    return r;
}
}
