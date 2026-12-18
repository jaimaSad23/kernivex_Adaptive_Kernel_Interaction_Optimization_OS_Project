#include "kernivex/io/completion_port.hpp"
#include <array>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <limits>

namespace kernivex::io {
using core::Error;
namespace {
constexpr ULONG_PTR owner_key=0x4b58;
constexpr std::size_t max_gather=2*transport::max_batch;
struct Slot { OVERLAPPED op{}; WSABUF buffer{}; DWORD flags=0; bool pending=false; };
struct Failure {
    enum class Kind { none,win32,winsock,timeout,protocol,peer } kind=Kind::none;
    DWORD code=0;
};
std::size_t request_size(const Request& r) noexcept {
    if(!r.input.empty()) return r.input.size();
    if(!r.output.empty()) return r.output.size();
    std::size_t total=0;for(const auto& b:r.gather) total+=b.len;
    return total;
}
Error make_error(Failure f) {
    switch(f.kind) {
    case Failure::Kind::win32:return Error::win32("IOCP operation",f.code);
    case Failure::Kind::winsock:return Error::winsock("IOCP socket issue",static_cast<int>(f.code));
    case Failure::Kind::timeout:return Error::kernivex("IOCP","deadline exceeded; outstanding operations drained",exit_code::kTimeout);
    case Failure::Kind::peer:return Error::kernivex("IOCP","owned peer exited",exit_code::kRuntimeError);
    default:return Error::kernivex("IOCP","invalid request or completion packet",exit_code::kRuntimeError);
    }
}
}
[[noreturn]] void fatal_unretired(const char* reason) noexcept {
    std::fprintf(stderr,"KERNIVEX: %s; cannot prove I/O retirement; terminating run\n",reason);
    std::fflush(stderr);
    (void)::TerminateProcess(::GetCurrentProcess(),exit_code::kRuntimeError);
    std::_Exit(exit_code::kRuntimeError);
}
core::Result<void> CompletionPort::attach(HANDLE h,bool socket) {
    if(port_||!h||h==INVALID_HANDLE_VALUE) return make_error({Failure::Kind::protocol});
    core::UniqueHandle p(::CreateIoCompletionPort(h,nullptr,owner_key,1));
    if(!p) return Error::last_win32("CreateIoCompletionPort");
    handle_=h;socket_=socket;file_=!socket&&::GetFileType(h)==FILE_TYPE_DISK;port_=std::move(p);return {};
}
core::Result<void> CompletionPort::run(std::span<Request> req,transport::Stats& s,process::Deadline deadline,HANDLE peer) {
    if(!port_||req.empty()||req.size()>max_depth||(!file_&&req.size()!=1)) return make_error({Failure::Kind::protocol});
    std::uint64_t end=0;
    for(std::size_t index=0;index<req.size();++index) {
        auto& r=req[index];
        const auto size=request_size(r);
        const int kinds=int(!r.input.empty())+int(!r.output.empty())+int(!r.gather.empty());
        if(kinds!=1||size==0||size>(std::numeric_limits<DWORD>::max)()||(!r.gather.empty()&&(!socket_||req.size()!=1||r.gather.size()>max_gather)))
            return make_error({Failure::Kind::protocol});
        for(const auto& b:r.gather) if(!b.len||!b.buf) return make_error({Failure::Kind::protocol});
        if(file_&&r.offset>static_cast<std::uint64_t>((std::numeric_limits<std::int64_t>::max)())-size) return make_error({Failure::Kind::protocol});
        if(req.size()>1&&(r.input.empty()||r.offset<end)) return make_error({Failure::Kind::protocol});
        if(req.size()>1) {
            const auto start=reinterpret_cast<std::uintptr_t>(r.input.data());
            for(std::size_t previous=0;previous<index;++previous) {
                const auto other=reinterpret_cast<std::uintptr_t>(req[previous].input.data());
                if((start<=other&&other-start<r.input.size())||(other<start&&start-other<req[previous].input.size()))
                    return make_error({Failure::Kind::protocol});
            }
        }
        end=r.offset+size;
        r.transferred=r.issue_error=r.completion_error=r.cancel_error=0;
        r.submitted=r.retired=r.cancel_requested=false;
    }
    std::array<Slot,max_depth> slots{};
    std::size_t outstanding=0;
    Failure first{};
    auto fail=[&](Failure f) noexcept { if(first.kind==Failure::Kind::none) first=f; };
    // No allocations, throwing operations, or user callbacks from the first
    // submission until all completion packets are retired.
    for(std::size_t i=0;i<req.size();++i) {
        if(!process::remaining_ms(deadline)) {fail({Failure::Kind::timeout});break;}
        if(peer) {++s.peer_checks; if(::WaitForSingleObject(peer,0)==WAIT_OBJECT_0) {fail({Failure::Kind::peer});break;}}
        auto& r=req[i];auto& slot=slots[i];const bool read=!r.input.empty();
        const DWORD size=static_cast<DWORD>(request_size(r));
        slot.op.Offset=static_cast<DWORD>(r.offset);slot.op.OffsetHigh=static_cast<DWORD>(r.offset>>32);
        ++s.submissions;if(read) ++s.read_calls;else ++s.write_calls;
        if(socket_) {
            slot.buffer.len=size;slot.buffer.buf=reinterpret_cast<char*>(read?r.input.data():const_cast<std::uint8_t*>(r.output.data()));
            const SOCKET sock=reinterpret_cast<SOCKET>(handle_);
            int rc;
            if(!r.gather.empty()) // scatter/gather send: several buffers, one WSASend
                rc=::WSASend(sock,const_cast<LPWSABUF>(r.gather.data()),static_cast<DWORD>(r.gather.size()),nullptr,0,&slot.op,nullptr);
            else rc=read?::WSARecv(sock,&slot.buffer,1,nullptr,&slot.flags,&slot.op,nullptr):
                ::WSASend(sock,&slot.buffer,1,nullptr,0,&slot.op,nullptr);
            if(rc==SOCKET_ERROR) {
                const int e=::WSAGetLastError();
                if(e!=WSA_IO_PENDING) {r.issue_error=static_cast<DWORD>(e);fail({Failure::Kind::winsock,static_cast<DWORD>(e)});break;}
            }
        } else {
            const BOOL ok=read?::ReadFile(handle_,r.input.data(),size,nullptr,&slot.op):
                ::WriteFile(handle_,r.output.data(),size,nullptr,&slot.op);
            if(!ok) {const DWORD e=::GetLastError();if(e!=ERROR_IO_PENDING) {r.issue_error=e;fail({Failure::Kind::win32,e});break;}}
        }
        slot.pending=true;r.submitted=true;++outstanding;
    }
    // Dispatch by both pointer and key; never dereference an unknown pointer.
    // A failed completion with a non-null OVERLAPPED is a retired failed operation.
    // Returns true when the operation completed successfully.
    auto retire=[&](OVERLAPPED* op,ULONG_PTR key,bool ok,DWORD error,DWORD bytes) noexcept -> bool {
        std::size_t i=0;for(;i<req.size();++i) if(op==&slots[i].op) break;
        if(i==req.size()||!slots[i].pending) {fail({Failure::Kind::protocol});return false;}
        // This is a dequeued packet for a known outstanding operation even
        // if the completion key is unexpected. Do not lose its retirement.
        slots[i].pending=false;--outstanding;req[i].retired=true;req[i].completion_error=error;
        if(key!=owner_key) fail({Failure::Kind::protocol});
        if(!ok) {fail({Failure::Kind::win32,error});return false;}
        ++s.completions;req[i].transferred=bytes;
        if(bytes>request_size(req[i])) fail({Failure::Kind::protocol});
        return true;
    };
    // Ordered pipe/socket stream (one request): GetQueuedCompletionStatus.
    auto pop_single=[&](DWORD wait) noexcept {
        DWORD bytes=0;ULONG_PTR key=0;OVERLAPPED* op=nullptr;
        ++s.completion_queries; // one completion-port retrieval call, not also a separate wait API.
        const BOOL ok=::GetQueuedCompletionStatus(port_.get(),&bytes,&key,&op,wait);
        const DWORD error=ok?ERROR_SUCCESS : ::GetLastError();
        if(!op) {if(ok||error!=WAIT_TIMEOUT) fail({Failure::Kind::win32,error});return;}
        if(retire(op,key,ok!=FALSE,error,bytes)) ++s.wakeups;
    };
    // Multi-request file group: GetQueuedCompletionStatusEx dequeues every packet
    // that is already queued in ONE call, so completion_queries < completions.
    // The per-packet status is OVERLAPPED_ENTRY::Internal (NTSTATUS, 0 = success);
    // for a failed packet GetOverlappedResult supplies the Win32 error code.
    auto pop_batch=[&](DWORD wait) noexcept {
        std::array<OVERLAPPED_ENTRY,max_depth> entries{};ULONG got=0;
        ++s.completion_queries;
        if(!::GetQueuedCompletionStatusEx(port_.get(),entries.data(),static_cast<ULONG>(entries.size()),&got,wait,FALSE)) {
            const DWORD error=::GetLastError();
            if(error!=WAIT_TIMEOUT) fail({Failure::Kind::win32,error});
            return;
        }
        bool any=false;
        for(ULONG n=0;n<got;++n) {
            const auto& e=entries[n];
            if(!e.lpOverlapped) {fail({Failure::Kind::protocol});continue;}
            DWORD bytes=e.dwNumberOfBytesTransferred,error=ERROR_SUCCESS;
            bool ok=e.Internal==0;
            if(!ok) {
                DWORD ignored=0;
                if(::GetOverlappedResult(handle_,e.lpOverlapped,&ignored,FALSE)) error=ERROR_INVALID_DATA;
                else error=::GetLastError();
                if(error==ERROR_SUCCESS||error==ERROR_IO_INCOMPLETE) error=ERROR_INVALID_DATA;
            }
            if(retire(e.lpOverlapped,e.lpCompletionKey,ok,error,bytes)) any=true;
        }
        if(any) ++s.wakeups; // one thread wake-up for the whole batch
    };
    auto pop=[&](DWORD wait) noexcept { if(req.size()>1) pop_batch(wait); else pop_single(wait); };
    while(outstanding&&first.kind==Failure::Kind::none) {
        const auto left=process::remaining_ms(deadline);
        if(!left) {fail({Failure::Kind::timeout});break;}
        pop((std::min)(left,DWORD(50)));
        if(outstanding&&peer) {++s.peer_checks;if(::WaitForSingleObject(peer,0)==WAIT_OBJECT_0) fail({Failure::Kind::peer});}
    }
    if(outstanding) {
        for(std::size_t i=0;i<req.size();++i) if(slots[i].pending) {
            ++s.cancel_calls;req[i].cancel_requested=true;
            if(!::CancelIoEx(handle_,&slots[i].op)) req[i].cancel_error=::GetLastError();
        }
        const auto drain=process::after(std::chrono::milliseconds(2000));
        while(outstanding) {
            const auto left=process::remaining_ms(drain);
            if(!left) fatal_unretired("IOCP cancellation drain timed out");
            pop((std::min)(left,DWORD(50)));
        }
    }
    if(first.kind!=Failure::Kind::none) return make_error(first);
    return {};
}
}
