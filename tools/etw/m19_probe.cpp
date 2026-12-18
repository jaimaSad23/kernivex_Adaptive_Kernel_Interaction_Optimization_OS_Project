// Standalone Windows capability check. No changes to the benchmark executable.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <evntrace.h>
#include <evntcons.h>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <iterator>
#include <string>

namespace {
constexpr GUID kernel={0x9e814aad,0x3204,0x11d2,{0x9a,0x82,0x00,0x60,0x08,0xa8,0x69,0x39}};
constexpr GUID thread_provider={0x3d6fa8d1,0xfe05,0x11d0,{0x9d,0xda,0x00,0xc0,0x4f,0xd7,0xba,0x7c}};
constexpr GUID perf_provider={0xce1dbfb4,0x137e,0x4da6,{0x87,0xb0,0x3f,0x59,0xaa,0x10,0x2c,0xbc}};
struct Properties { EVENT_TRACE_PROPERTIES p{}; wchar_t name[128]{}; wchar_t path[1024]{}; };
struct Counts {
    DWORD pid=GetCurrentProcessId(),tid=GetCurrentThreadId();
    LONGLONG begin=0,end=0;
    unsigned long long calls=0,switches=0;
    bool uncertain_calls=false,uncertain_switches=false;
};
void WINAPI record(EVENT_RECORD* r) {
    auto& c=*static_cast<Counts*>(r->UserContext);
    const auto& h=r->EventHeader;
    if(h.TimeStamp.QuadPart<c.begin||h.TimeStamp.QuadPart>c.end)return;
    if(IsEqualGUID(h.ProviderId,perf_provider)&&h.EventDescriptor.Opcode==51){
        if(h.ThreadId==MAXDWORD||(h.ThreadId==c.tid&&h.ProcessId!=c.pid))c.uncertain_calls=true;
        if(h.ThreadId==c.tid&&h.ProcessId==c.pid)++c.calls;
    }
    if(IsEqualGUID(h.ProviderId,thread_provider)&&h.EventDescriptor.Opcode==36){
        if(h.EventDescriptor.Version!=2||r->UserDataLength<sizeof(DWORD)||!r->UserData){c.uncertain_switches=true;return;}
        DWORD scheduled=0;std::memcpy(&scheduled,r->UserData,sizeof scheduled);
        if(scheduled==c.tid)++c.switches;
    }
}
void report(const char* status,const char* stage,ULONG code,const Counts& c,
            const EVENT_TRACE_PROPERTIES* stats=nullptr,bool decoded=false) {
    bool clean=decoded&&stats&&stats->EventsLost==0&&stats->LogBuffersLost==0;
    auto number=[](bool known,unsigned long long n){return known?std::to_string(n):std::string("null");};
    std::printf("{\"schema\":\"kernivex.etw.v1\",\"status\":\"%s\",\"stage\":\"%s\",\"win32_code\":%lu,"
        "\"scope\":\"controlled probe thread only\",\"pid\":%lu,\"tid\":%lu,\"events_lost\":%s,"
        "\"log_buffers_lost\":%s,\"nt_syscalls\":%s,\"context_switches_in\":%s}\n",
        status,stage,code,c.pid,c.tid,number(stats!=nullptr,stats?stats->EventsLost:0).c_str(),
        number(stats!=nullptr,stats?stats->LogBuffersLost:0).c_str(),
        number(clean&&c.calls&&!c.uncertain_calls,c.calls).c_str(),
        number(clean&&c.switches&&!c.uncertain_switches,c.switches).c_str());
}
}
int wmain(int argc,wchar_t** argv){
    Counts counts;
    if(argc!=2||std::wcslen(argv[1])>=1024)return 2;
    Properties props;
    auto& p=props.p;
    p.Wnode.BufferSize=sizeof(props);p.Wnode.Flags=WNODE_FLAG_TRACED_GUID;
    p.Wnode.Guid=kernel;p.Wnode.ClientContext=1;
    p.LogFileMode=EVENT_TRACE_FILE_MODE_SEQUENTIAL;p.MaximumFileSize=64;
    p.EnableFlags=EVENT_TRACE_FLAG_CSWITCH|EVENT_TRACE_FLAG_SYSTEMCALL;
    p.LoggerNameOffset=FIELD_OFFSET(Properties,name);p.LogFileNameOffset=FIELD_OFFSET(Properties,path);
    wcscpy_s(props.path,argv[1]);
    HANDLE event=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    if(!event){report("error","CreateEvent",GetLastError(),counts);return 1;}
    TRACEHANDLE session=0;
    ULONG rc=StartTraceW(&session,L"NT Kernel Logger",&p);
    if(rc!=ERROR_SUCCESS){
        CloseHandle(event);
        bool blocked=rc==ERROR_ACCESS_DENIED||rc==ERROR_PRIVILEGE_NOT_HELD||rc==ERROR_ALREADY_EXISTS||rc==ERROR_NOT_SUPPORTED;
        report(blocked?"blocked":"error","StartTrace",rc,counts);return blocked?0:1;
    }
    LARGE_INTEGER start{},end{};QueryPerformanceCounter(&start);
    bool ok=true;
    for(unsigned i=0;i<64;++i){
        if(!SetEvent(event)||WaitForSingleObject(event,0)!=WAIT_OBJECT_0){ok=false;break;}
        Sleep(2);
    }
    QueryPerformanceCounter(&end);counts.begin=start.QuadPart;counts.end=end.QuadPart;
    CloseHandle(event);
    // Operate only on the session successfully created above.
    rc=ControlTraceW(session,nullptr,&p,EVENT_TRACE_CONTROL_STOP);
    if(rc!=ERROR_SUCCESS){report("error","ControlTraceStop",rc,counts);return 1;}
    if(!ok){report("error","workload",0,counts,&p);return 1;}
    EVENT_TRACE_LOGFILEW log{};log.LogFileName=argv[1];log.Context=&counts;
    log.ProcessTraceMode=PROCESS_TRACE_MODE_EVENT_RECORD|PROCESS_TRACE_MODE_RAW_TIMESTAMP;
    log.EventRecordCallback=record;
    TRACEHANDLE trace=OpenTraceW(&log);
    if(trace==INVALID_PROCESSTRACE_HANDLE){report("error","OpenTrace",GetLastError(),counts,&p);return 1;}
    rc=ProcessTrace(&trace,1,nullptr,nullptr);CloseTrace(trace);
    if(rc!=ERROR_SUCCESS){report("error","ProcessTrace",rc,counts,&p);return 1;}
    const bool reliable=!p.EventsLost&&!p.LogBuffersLost&&counts.calls&&counts.switches&&!counts.uncertain_calls&&!counts.uncertain_switches;
    report(reliable?"verified":"limited","decoded",0,counts,&p,true);return 0;
}
