// KERNIVEX M11: real log processing through the shared benchmark pipeline.
#include "kernivex/build_info.hpp"
#include "kernivex/core/text.hpp"
#include "kernivex/core/json_writer.hpp"
#include "kernivex/telemetry/capabilities.hpp"
#include "kernivex/runtime/benchmark.hpp"
#include <algorithm>
#include <array>
#include <cstdio>
#include <exception>
#include <limits>
namespace {
using namespace kernivex;
using core::OptionSpec;using core::OptionKind;
constexpr std::array options{
    OptionSpec{"--help","-h"},OptionSpec{"--version",""},OptionSpec{"--json",""},
    OptionSpec{"--input","",OptionKind::String},OptionSpec{"--generate-lines","",OptionKind::Integer,1,5000000},
    OptionSpec{"--weight","",OptionKind::String},OptionSpec{"--ablation","",OptionKind::String},OptionSpec{"--contention","",OptionKind::String},OptionSpec{"--mode","",OptionKind::String},OptionSpec{"--transport","",OptionKind::String},
    OptionSpec{"--exec","",OptionKind::String},OptionSpec{"--notify","",OptionKind::String},OptionSpec{"--calibration","",OptionKind::String},
    OptionSpec{"--file-backend","",OptionKind::String},OptionSpec{"--queue-depth","",OptionKind::Integer,1,16},
    OptionSpec{"--seed","",OptionKind::Integer,0,(std::numeric_limits<std::int64_t>::max)()},
    OptionSpec{"--batch","",OptionKind::Integer,1,128},OptionSpec{"--max-wait-us","",OptionKind::Integer,0,100000},
    OptionSpec{"--deadline-us","",OptionKind::Integer,0,10000000},OptionSpec{"--timeout-s","",OptionKind::Integer,1,3600}
};
constexpr std::array conflicts{core::OptionConflict{"--input","--generate-lines"}};
int usage(const std::string& text){std::fprintf(stderr,"kernivex_demo: error: %s\nRun 'kernivex_demo --help' for usage.\n",text.c_str());return exit_code::kUsageError;}
void help(){std::printf(
    "Usage: kernivex_demo [options]\nKERNIVEX %s (%s) log-processing demo\n"
    "  --input PATH | --generate-lines N (default 200000, max 5000000)\n"
    "  --mode static|fixed|queue-adaptive|drab|threshold-migration|camo|independent|jaco|predictive|jaco-x --transport pipe|socket|shm\n"
    "  --exec sync|iocp (pipe/socket only) --file-backend iocp|ioring (file input only; default ioring with safe fallback)\n"
    "  --queue-depth N (file reads only; adaptive maximum 1..16, default 8)\n"
    "  --batch N --max-wait-us N --deadline-us N --seed N --timeout-s N\n"
    "  --notify per-message|per-batch|sleep-flag|grouped (SHM only)\n"
    "  --calibration PATH (measured model for CAMO and M16 modes)\n"
    "  --weight TERM-half|TERM-double (JACO-X sensitivity study)\n  --ablation none|no-depth|no-notify|no-uncertainty|no-prediction|no-migration|no-hysteresis (JACO-X)\n  --contention none|cpu|memory\n  --json --help --version\n"
    "Records are LF/CRLF-delimited bytes, including newline; final unterminated line accepted.\n"
    "Example: INFO status=200 latency_us=150 request=1\n"
    "Unknown fields are counted; empty files and lines longer than 16344 bytes are rejected.\n",
    build_info::kVersion,build_info::kMilestone);}
}
int wmain(int argc,wchar_t* argv[]) {
    using namespace kernivex;
    if(telemetry::is_probe_child_invocation(argc,argv))return telemetry::kProbeChildExitCode;
    const auto args=core::utf8_arguments(argc,argv);
    auto a=core::parse_command_line(args,options,{},conflicts);
    if(!a.ok())return usage(a.message);
    if(a.has("--help")||a.has("--version")) {
        if(a.flags.size()!=1||!a.integers.empty()||!a.strings.empty())return usage("help or version must be used alone");
        if(a.has("--help"))help();else std::printf("kernivex_demo %s (milestone %s, %s build, %s %s, target %s)\n",build_info::kVersion,build_info::kMilestone,build_info::kBuildType,build_info::kCompilerId,build_info::kCompilerVersion,build_info::kTargetArchitecture);
        return 0;
    }
    runtime::DemoSource source;
    if(auto input=a.string_value("--input"))source.input=std::filesystem::path(core::to_wide(*input));
    source.generated_lines=static_cast<std::uint64_t>(a.integer_value("--generate-lines").value_or(200000));
    if(!source.input&&(a.has("--queue-depth")||a.has("--file-backend")))return usage("file backend and queue depth require --input");
    source.file_depth=static_cast<std::uint32_t>(a.integer_value("--queue-depth").value_or(8));
    const auto backend=a.string_value("--file-backend").value_or("ioring");
    if(backend=="ioring")source.file_backend=io::FileBackend::prefer_ring;
    else if(backend=="iocp")source.file_backend=io::FileBackend::iocp;
    else return usage("unknown file backend");
    a.integers.erase("--queue-depth"); // ordered IPC stays at depth 1
    auto config=runtime::parse_bench_config(a);if(!config)return usage(config.error().message());
    const auto& c=config.value();
    auto execute=[&]()->core::Result<runtime::BenchResult>{
        try{return runtime::run_demo(c,source);}catch(const std::exception& e){return core::Error::kernivex("demo",e.what(),exit_code::kRuntimeError);}catch(...){return core::Error::kernivex("demo","unexpected exception",exit_code::kRuntimeError);}
    };
    auto r=execute();
    if(!r){
        std::fprintf(stderr,"%s\n",r.error().to_string().c_str());
        if(a.has("--json")){core::JsonWriter j;j.begin_object().key("schema").string_value("kernivex.demo.v1").key("status").string_value("error").key("checksum_ok").bool_value(false).key("exit_code").int_value(r.error().exit_code()).key("error").string_value(r.error().to_string()).end_object();std::puts(j.str().c_str());}
        return r.error().exit_code();
    }
    const auto& v=r.value();const auto& l=*v.logs;
    if(a.has("--json")){auto json=runtime::demo_json(c,source,v);std::puts(json.c_str());}
    else {
        std::printf("KERNIVEX log demo: integrity verified, %llu lines, %llu bytes, checksum %llu\n",static_cast<unsigned long long>(l.lines),static_cast<unsigned long long>(l.bytes),static_cast<unsigned long long>(v.consumer.checksum));
        std::printf("DEBUG=%llu INFO=%llu WARN=%llu ERROR=%llu unknown=%llu; IPC P99 %.3f us\n",static_cast<unsigned long long>(l.severity[0]),static_cast<unsigned long long>(l.severity[1]),static_cast<unsigned long long>(l.severity[2]),static_cast<unsigned long long>(l.severity[3]),static_cast<unsigned long long>(l.severity[4]),static_cast<double>(v.consumer.latency.p99)/1000);
        std::array<std::pair<std::uint64_t,unsigned>,500> top{};
        for(unsigned i=0;i<top.size();++i)top[i]={l.status[i],100+i};
        std::sort(top.begin(),top.end(),[](auto x,auto y){return x.first!=y.first?x.first>y.first:x.second<y.second;});
        std::printf("Top status codes:");for(unsigned i=0;i<5&&top[i].first;++i)std::printf(" %u=%llu",top[i].second,static_cast<unsigned long long>(top[i].first));
        std::printf("; unknown=%llu\n",static_cast<unsigned long long>(l.status[500]));
        if(l.latency_count)std::printf("Logged latency mean %.3f us, max %llu us (%llu samples)\n",static_cast<double>(l.latency_sum_us)/static_cast<double>(l.latency_count),static_cast<unsigned long long>(l.latency_max_us),static_cast<unsigned long long>(l.latency_count));
        if(v.file)std::printf("File backend at end: %s, ring submissions=%llu, reads=%llu, fallback=%llu\n",v.file->ring_active?"ioring":"iocp",static_cast<unsigned long long>(v.file->ring_submit_calls),static_cast<unsigned long long>(v.file->read_operations),static_cast<unsigned long long>(v.file->fallback_count));
        std::puts("Use --json for full latency, controller and I/O metrics.");
    }
    return 0;
}
