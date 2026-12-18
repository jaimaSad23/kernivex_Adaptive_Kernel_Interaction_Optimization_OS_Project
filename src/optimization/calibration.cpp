#include "kernivex/optimization/calibration.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <fstream>
#include <map>
#include <stdexcept>
#include <tuple>
namespace kernivex::optimization {
namespace {
constexpr std::size_t max_bytes=2*1024*1024;
struct Value {
    enum class Type {number,string,array,object,other} type=Type::other;
    double number=0;std::string str;std::vector<Value> array;std::map<std::string,Value> object;
};
[[noreturn]] void bad(const char* m){throw std::runtime_error(m);}
class Parser {
public:
    explicit Parser(std::string_view s):s_(s){}
    Value parse(){auto v=value(0);ws();if(i_!=s_.size())bad("trailing JSON text");return v;}
private:
    std::string_view s_;std::size_t i_=0,nodes_=0;
    void ws(){while(i_<s_.size()&&(s_[i_]==' '||s_[i_]=='\r'||s_[i_]=='\n'||s_[i_]=='\t'))++i_;}
    bool take(char c){ws();if(i_<s_.size()&&s_[i_]==c){++i_;return true;}return false;}
    void require(char c){if(!take(c))bad("unexpected JSON character");}
    int hex(char c){if(c>='0'&&c<='9')return c-'0';if(c>='a'&&c<='f')return c-'a'+10;if(c>='A'&&c<='F')return c-'A'+10;bad("invalid JSON hex escape");}
    std::string string(){
        require('"');std::string out;
        while(i_<s_.size()){
            char c=s_[i_++];if(c=='"')return out;
            if(static_cast<unsigned char>(c)<32)bad("invalid JSON string");
            if(c=='\\'){
                if(i_==s_.size())bad("truncated JSON escape");
                c=s_[i_++];switch(c){
                case '"':case '\\':case '/':break;
                case 'b':c='\b';break;case 'f':c='\f';break;case 'n':c='\n';break;case 'r':c='\r';break;case 't':c='\t';break;
                case 'u':{if(s_.size()-i_<4)bad("short JSON unicode escape");unsigned v=0;for(int j=0;j<4;++j)v=v*16+hex(s_[i_++]);if(v>127||v==0)bad("calibration identifiers must be ASCII");c=static_cast<char>(v);break;}
                default:bad("unknown JSON escape");}
            }
            out+=c;if(out.size()>1024)bad("oversized JSON string");
        }bad("unterminated JSON string");
    }
    Value value(unsigned depth){
        ws();if(depth>8||++nodes_>20000||i_>=s_.size())bad("JSON depth/node/end limit");
        Value v;
        if(s_[i_]=='"'){v.type=Value::Type::string;v.str=string();return v;}
        if(take('{')){v.type=Value::Type::object;if(take('}'))return v;do{
            auto key=string();require(':');auto child=value(depth+1);if(!v.object.emplace(std::move(key),std::move(child)).second)bad("duplicate JSON key");
        }while(take(','));require('}');return v;}
        if(take('[')){v.type=Value::Type::array;if(take(']'))return v;do{v.array.push_back(value(depth+1));}while(take(','));require(']');return v;}
        for(auto word:{std::string_view("true"),std::string_view("false"),std::string_view("null")})if(s_.substr(i_,word.size())==word){i_+=word.size();return v;}
        const auto start=i_;if(s_[i_]=='-')++i_;
        auto digit=[&]{return i_<s_.size()&&s_[i_]>='0'&&s_[i_]<='9';};
        if(!digit())bad("invalid JSON number");if(s_[i_]=='0')++i_;else while(digit())++i_;
        if(i_<s_.size()&&s_[i_]=='.'){++i_;if(!digit())bad("invalid fraction");while(digit())++i_;}
        if(i_<s_.size()&&(s_[i_]=='e'||s_[i_]=='E')){++i_;if(i_<s_.size()&&(s_[i_]=='+'||s_[i_]=='-'))++i_;if(!digit())bad("invalid exponent");while(digit())++i_;}
        const auto parsed=std::from_chars(s_.data()+start,s_.data()+i_,v.number);
        if(parsed.ec!=std::errc{}||parsed.ptr!=s_.data()+i_||!std::isfinite(v.number))bad("invalid numeric value");
        v.type=Value::Type::number;return v;
    }
};
const Value& field(const Value& v,const char* key){auto it=v.object.find(key);if(v.type!=Value::Type::object||it==v.object.end())bad("missing calibration field");return it->second;}
std::string str(const Value& v){if(v.type!=Value::Type::string||v.str.empty())bad("expected calibration string");return v.str;}
double num(const Value& v,double low,double high){if(v.type!=Value::Type::number||v.number<low||v.number>high)bad("calibration number out of range");return v.number;}
std::uint32_t integer(const Value& v,unsigned low,unsigned high){auto n=num(v,low,high);if(std::floor(n)!=n)bad("expected calibration integer");return static_cast<std::uint32_t>(n);}
core::Error error(std::string msg){return core::Error::kernivex("calibration",std::move(msg),exit_code::kUsageError);}
}
core::Result<CalibrationTable> parse_calibration(std::string_view json){
    if(json.empty()||json.size()>max_bytes)return error("file size limit (2 MiB)");
    try{
        auto root=Parser(json).parse();
        if(str(field(root,"schema"))!="kernivex.calibration.v1")bad("unsupported calibration schema");
        CalibrationTable table;table.windows_build=str(field(root,"windows_build"));table.compiler=str(field(root,"compiler"));
        table.build_type=str(field(root,"build_type"));table.logical_processors=integer(field(root,"logical_processors"),1,1024);
        const auto& seeds=field(root,"seeds");
        if(seeds.type!=Value::Type::array||seeds.array.empty()||seeds.array.size()>20)bad("invalid seed list");
        for(auto& v:seeds.array){auto seed=integer(v,1000,1999);if(std::find(table.seeds.begin(),table.seeds.end(),seed)!=table.seeds.end())bad("duplicate seed");table.seeds.push_back(seed);}
        const auto& profiles=field(root,"profiles");if(profiles.type!=Value::Type::array||profiles.array.empty()||profiles.array.size()>256)bad("invalid calibration profiles");
        for(auto& v:profiles.array){
            CalibrationProfile p;auto t=str(field(v,"transport"));auto exec=str(field(v,"exec"));auto notify=str(field(v,"notify"));
            if(t=="pipe")p.kind=transport::Kind::pipe;else if(t=="socket")p.kind=transport::Kind::socket;else if(t=="shm")p.kind=transport::Kind::shm;else bad("unknown transport");
            if(exec=="iocp")p.iocp=true;else if(exec!="sync")bad("unknown exec");
            if(p.kind==transport::Kind::shm){
                if(p.iocp)bad("SHM IOCP not supported");
                if(notify=="per-message")p.notify=transport::Notify::per_message;else if(notify=="per-batch")p.notify=transport::Notify::per_batch;
                else if(notify=="grouped")p.notify=transport::Notify::grouped;else if(notify!="sleep-flag")bad("unknown notify");
            }else if(notify!="kernel")bad("expected kernel notification");
            p.size=integer(field(v,"size"),1,protocol::max_payload);
            p.fixed_us=num(field(v,"fixed_us"),0,1e9);p.byte_us=num(field(v,"byte_us"),0,1e6);
            if(p.fixed_us+p.byte_us<=0)bad("zero service model");
            p.cpu_us_per_message=num(field(v,"cpu_us_per_message"),0,1e9);p.calls_per_flush=num(field(v,"calls_per_flush"),0,1e9);
            p.notifications_per_flush=num(field(v,"notifications_per_flush"),0,1e9);
            p.memory_bytes=num(field(v,"memory_bytes"),1,memory::Budget::default_limit);p.p99_us=num(field(v,"p99_us"),0,1e12);
            p.reference_batch=num(field(v,"reference_batch"),1,128);p.measured_rate=num(field(v,"measured_rate"),0.000001,1e9);p.samples=integer(field(v,"samples"),2,1000);
            for(auto& old:table.profiles)if(std::tie(old.kind,old.iocp,old.notify,old.size)==std::tie(p.kind,p.iocp,p.notify,p.size))bad("duplicate profile");
            table.profiles.push_back(p);
        }
        // A partial table cannot silently omit an eligible sync IPC transport.
        for(auto t:{transport::Kind::pipe,transport::Kind::socket,transport::Kind::shm})
            if(!table.lookup(t,false,transport::Notify::sleep_flag,protocol::max_payload))bad("missing sync transport profile");
        return table;
    }catch(const std::exception& e){return error(e.what());}
}
core::Result<CalibrationTable> load_calibration(const std::filesystem::path& path){
    std::ifstream in(path,std::ios::binary|std::ios::ate);if(!in)return error("cannot open calibration file");
    auto n=in.tellg();if(n<=0||n>static_cast<std::streamoff>(max_bytes))return error("file size limit (2 MiB)");
    std::string s(static_cast<std::size_t>(n),'\0');in.seekg(0);if(!in.read(s.data(),static_cast<std::streamsize>(s.size())))return error("cannot read calibration file");
    return parse_calibration(s);
}
const CalibrationProfile* CalibrationTable::lookup(transport::Kind kind,bool iocp,transport::Notify notify,double size)const noexcept {
    if(!std::isfinite(size)||size<1||size>protocol::max_payload)return nullptr;
    if(kind!=transport::Kind::shm)notify=transport::Notify::sleep_flag;
    const CalibrationProfile* above=nullptr;
    for(auto& p:profiles)if(p.kind==kind&&p.iocp==iocp&&p.notify==notify){
        if(p.size>=size&&(!above||p.size<above->size))above=&p;
    }
    return above;
}
std::optional<Prediction> CalibrationTable::predict(transport::Kind kind,bool iocp,transport::Notify notify,double size,double batch,double wait_us,double rate,double rate_hi)const noexcept {
    auto p=lookup(kind,iocp,notify,size);
    if(!p||!std::isfinite(batch)||batch<1||batch>128||!std::isfinite(wait_us)||wait_us<0||
       !std::isfinite(rate)||rate<0||!std::isfinite(rate_hi)||rate_hi<rate)return {};
    // 64 KiB encoded bytes constraint, including the 40-byte wire header.
    batch=(std::min)(batch,std::floor(65536/(size+protocol::header_size)));
    Prediction x;x.service_us=p->fixed_us+p->byte_us*batch*size;
    x.rho=rate_hi*x.service_us/(batch*1e6);
    const auto rho=(std::min)(rate*x.service_us/(batch*1e6),0.99);
    const double fill=rate>0?(std::min)(wait_us,(batch-1)*1e6/rate):wait_us;
    x.latency_us=fill+x.service_us+x.service_us*rho/(1-rho);
    x.cpu_us=p->cpu_us_per_message;x.calls_per_message=p->calls_per_flush/batch;x.notifications_per_message=p->notifications_per_flush/batch;
    x.memory_bytes=p->memory_bytes;x.feasible=x.rho<0.85&&x.memory_bytes<=memory::Budget::default_limit;
    if(!std::isfinite(x.latency_us)||!std::isfinite(x.rho))return {};
    return x;
}
}
