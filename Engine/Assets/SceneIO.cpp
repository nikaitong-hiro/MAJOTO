#include "Assets/SceneIO.hpp"
#include "Platform/Platform.hpp"
#include <algorithm>
#include <bit>
#include <cstring>
#include <iomanip>
#include <sstream>
#include <unordered_set>
#include <unordered_map>

namespace ge::assets {
namespace {
using namespace scene;
constexpr unsigned limit=100000;
void require(bool ok,std::string message){
    if(!ok) throw std::invalid_argument(std::move(message));
}
void read_vec(std::istream& input,Vec3& v){ input>>v.x>>v.y>>v.z; }
void print_vec(std::ostream& out,Vec3 v){out<<' '<<v.x<<' '<<v.y<<' '<<v.z;}
Id read_id(std::istream& input){
    input>>std::ws;
    require(input.peek()!='-',"negative ID");
    Id value{};
    require(bool(input>>value),"invalid ID");
    return value;
}
Kind kind(std::string_view name){
    for(unsigned i=0;i<=unsigned(Kind::pier);++i) if(label(Kind(i))==name) return Kind(i);
    throw std::invalid_argument("unknown kind "+std::string(name));
}
static_assert(std::endian::native==std::endian::little);
struct Writer {
    std::vector<std::byte> data;
    template<typename T> void put(T n){
        static_assert(std::is_arithmetic_v<T>);
        auto start=reinterpret_cast<const std::byte*>(&n);
        data.insert(data.end(),start,start+sizeof(T));
    }
    void vec(Vec3 p){put(p.x);put(p.y);put(p.z);}
    void str(const std::string& s){
        put(unsigned(s.size()));
        auto start=reinterpret_cast<const std::byte*>(s.data());
        data.insert(data.end(),start,start+s.size());
    }
};
struct Reader{
    std::span<const std::byte> data;
    template<typename T> T get(){
        require(data.size()>=sizeof(T),"truncated package");
        T x; std::memcpy(&x,data.data(),sizeof(T));data=data.subspan(sizeof(T));return x;
    }
    Vec3 vec(){return {get<double>(),get<double>(),get<double>()};}
    std::string str(){
        auto n=get<unsigned>(); require(n<=80 && n<=data.size(),"invalid string length");
        std::string s(reinterpret_cast<const char*>(data.data()),n);data=data.subspan(n);return s;
    }
};
unsigned checksum(std::span<const std::byte> src){
    unsigned h=2166136261u;
    for(std::byte b:src) h=(h^std::to_integer<unsigned>(b))*16777619u;
    return h;
}
constexpr unsigned magic=0x354b5047; // GPK5
}
const Asset& Package::asset(Id id) const{
    for(const auto& a:assets) if(a.id==id) return a;
    throw std::invalid_argument("missing asset "+std::to_string(id));
}
std::string Package::cpp() const{
    if(!bridge_header) return {};
    std::ostringstream header;
    header<<"#pragma once\nnamespace valley {\n";
    for(auto& obj:scene.objects) if(obj.kind==Kind::bridge){
        header<<"inline constexpr double bridgeLimitNs = "<<std::setprecision(17)<<obj.body.strength<<";\n}\n";
        return header.str();
    }
    throw std::invalid_argument("missing target for BridgePolicy.hpp");
}
void Package::validate() const {
    require(light<3,"invalid lighting preset");
    if(bridge_header) require(std::count_if(scene.objects.begin(),scene.objects.end(),
        [](auto& obj){return obj.kind==Kind::bridge;})==1,"bridge policy needs exactly one bridge");
    logic::Program program(flow);
    require(!assets.empty() && assets.size()<=limit && !scene.objects.empty() && scene.objects.size()<=limit,
            "invalid object/asset count");
    std::unordered_map<Id,Id> parents;
    for(auto& a:assets){
        require(a.id && a.version && !a.name.empty() && a.name.size()<=80 && a.color<=0xffffff &&
            a.name.find_first_of("\r\n")==std::string::npos,"invalid asset "+std::to_string(a.id));
        auto surface=a.surface;
        require(surface.roughness>=.08 && surface.roughness<=1 && surface.metallic>=0 && surface.metallic<=1,
            "invalid material "+std::to_string(a.id)+" (roughness 0.08..1, metallic 0..1)");
        require(parents.emplace(a.id,a.parent).second,"duplicate asset "+std::to_string(a.id));
    }
    std::unordered_set<Id> done;
    for(auto& a:assets){
        std::unordered_set<Id> path;
        for(Id i=a.id;i && !done.contains(i);i=parents.at(i)){
            require(parents.contains(i),"missing dependency "+std::to_string(i));
            require(path.insert(i).second,"dependency cycle at "+std::to_string(i));
        }
        done.insert(path.begin(),path.end());
    }
    std::unordered_set<Id> ids;
    for(auto& o:scene.objects){
        scene::validate(o);
        require(ids.insert(o.id).second,"duplicate object "+std::to_string(o.id));
        require(parents.contains(o.asset),"object "+std::to_string(o.id)+" missing asset "+std::to_string(o.asset));
    }
    for(auto& o:scene.objects) require(!o.target || ids.contains(o.target),"object "+std::to_string(o.id)+" missing target "+std::to_string(o.target));
}
Package parse(std::string_view source){
    std::istringstream lines{std::string(source)};
    std::string line;
    unsigned n=0,version=0;
    bool ended=false,policy_seen=false,settings_seen=false;
    Package p;
    try {
        while(std::getline(lines,line)){
            ++n;
            std::istringstream input(line);
            std::string op;
            if(!(input>>op) || op[0]=='#') continue;
            require(!ended,"extra data after end");
            if(!version){
                require(op=="GE_SCENE" && bool(input>>version),"missing GE_SCENE header");
                require(version>=1 && version<=5,"unsupported scene version "+std::to_string(version));
                if(version>=4) p.flow.nodes.clear();
            } else if(op=="settings" && version>=5){
                require(!settings_seen,"duplicate settings");
                settings_seen=true;input>>p.light>>p.bridge_header;
            } else if(op=="event" && version>=4){
                require(!policy_seen,"duplicated event policy");policy_seen=true;
                auto& rule=p.flow.policy;
                input>>rule.remote>>rule.offline>>rule.persistent>>rule.require_player;
            } else if(op=="node" && version>=4){
                logic::Node node;
                std::string name;
                input>>node.id>>name>>node.next>>node.otherwise>>node.slot>>node.value>>node.x>>node.y;
                node.op=logic::operation(name);
                require(p.flow.nodes.size()<64,"too many nodes");
                p.flow.nodes.push_back(node);
            } else if(op=="asset"){
                Asset a{};
                a.id=read_id(input);a.parent=read_id(input);
                input>>a.version>>std::hex>>a.color>>std::dec>>a.seed>>std::quoted(a.name);
                if(version>=3) input>>a.surface.roughness>>a.surface.metallic;
                p.assets.push_back(a);
            } else if(op=="entity"){
                Record r{}; std::string name;
                r.id=read_id(input); input>>name; r.kind=kind(name);
                r.asset=read_id(input); r.target=read_id(input);
                input>>std::quoted(r.name);
                read_vec(input,r.transform.position); read_vec(input,r.transform.size);
                if(version>=2) input>>r.transform.yaw; // v1 had no yaw; initialize to zero.
                read_vec(input,r.body.velocity);
                input>>r.body.mass>>r.body.strength;
                require(bool(input),"missing component fields");
                scene::validate(r);
                p.scene.objects.push_back(r);
            } else if(op=="end") ended=true;
            else throw std::invalid_argument("unknown directive "+op);
            require(bool(input),"bad value");
            std::string extra;
            require(!(input>>extra),"unexpected trailing field");
            require(p.scene.objects.size()<=limit && p.assets.size()<=limit,"record count limit");
        }
        require(ended,"missing end marker");
        require(version<4 || policy_seen,"missing event policy");
        require(version<5 || settings_seen,"missing settings");
        p.validate();
    } catch(const std::invalid_argument& e) {
        throw std::invalid_argument("scene line "+std::to_string(n)+": "+e.what());
    }
    return p;
}
std::string serialize(const Package& p){
    p.validate();
    std::ostringstream out; out<<"GE_SCENE 5\nsettings "<<p.light<<' '<<p.bridge_header<<'\n'<<std::setprecision(17);
    for(auto& a:p.assets)
        out<<"asset "<<a.id<<' '<<a.parent<<' '<<a.version<<' '<<std::hex<<a.color<<std::dec<<' '<<a.seed<<' '<<std::quoted(a.name)
           <<' '<<a.surface.roughness<<' '<<a.surface.metallic<<'\n';
    for(auto& r:p.scene.objects){
        out<<"entity "<<r.id<<' '<<label(r.kind)<<' '<<r.asset<<' '<<r.target<<' '<<std::quoted(r.name);
        print_vec(out,r.transform.position); print_vec(out,r.transform.size);
        out<<' '<<r.transform.yaw;
        print_vec(out,r.body.velocity);out<<' '<<r.body.mass<<' '<<r.body.strength<<'\n';
    }
    auto& rule=p.flow.policy;
    out<<"event "<<rule.remote<<' '<<rule.offline<<' '<<rule.persistent<<' '<<rule.require_player<<'\n';
    for(auto& n:p.flow.nodes)
        out<<"node "<<n.id<<' '<<logic::label(n.op)<<' '<<n.next<<' '<<n.otherwise<<' '<<n.slot<<' '
           <<n.value<<' '<<n.x<<' '<<n.y<<'\n';
    out<<"end\n"; return out.str();
}
Package import_source(const std::filesystem::path& file){
    auto raw=platform::read_file(file,16u<<20);
    try { return parse(std::string_view(reinterpret_cast<const char*>(raw.data()),raw.size())); }
    catch(const std::invalid_argument& e){ throw std::invalid_argument(file.string()+" "+e.what()); }
}
std::vector<std::byte> cook(const Package& p){
    p.validate();
    Writer w;
    w.put(magic); w.put(5u);w.put(unsigned(p.assets.size()));w.put(unsigned(p.scene.objects.size()));
    for(auto& a:p.assets){
        w.put(a.id);w.put(a.parent);w.put(a.version);w.put(a.color);w.put(a.seed);w.str(a.name);
        w.put(a.surface.roughness);w.put(a.surface.metallic);
    }
    for(auto& r:p.scene.objects){
        w.put(r.id);w.put(unsigned(r.kind));w.put(r.asset);w.put(r.target);w.str(r.name);
        w.vec(r.transform.position);w.vec(r.transform.size);w.put(r.transform.yaw);
        w.vec(r.body.velocity);w.put(r.body.mass);w.put(r.body.strength);
    }
    auto& flags=p.flow.policy;
    w.put(unsigned(flags.remote)|(flags.offline<<1)|(flags.persistent<<2)|(flags.require_player<<3));
    w.put(unsigned(p.flow.nodes.size()));
    for(auto& n:p.flow.nodes){
        w.put(n.id);w.put(unsigned(n.op));w.put(n.next);w.put(n.otherwise);w.put(n.slot);w.put(n.value);w.put(n.x);w.put(n.y);
    }
    w.put(p.light);w.put(unsigned(p.bridge_header));
    w.put(checksum(w.data));
    return std::move(w.data);
}
Package unpack(std::span<const std::byte> data){
    require(data.size()>=20,"truncated package header");
    Reader r{data.first(data.size()-4)}, trailer{data.last(4)};
    auto tag=r.get<unsigned>(),version=r.get<unsigned>();
    require(version>=2 && version<=5 && tag==0x304b5047u+(version<<24),"unsupported package format");
    require(checksum(data.first(data.size()-4))==trailer.get<unsigned>(),"package checksum mismatch");
    auto na=r.get<unsigned>(),no=r.get<unsigned>();
    require(na<=limit && no<=limit,"invalid package counts");
    Package p;
    for(unsigned i=0;i<na;++i){
        p.assets.push_back({r.get<Id>(),r.get<Id>(),r.get<unsigned>(),r.get<unsigned>(),r.get<unsigned>(),r.str()});
        if(version>=3) p.assets.back().surface={r.get<double>(),r.get<double>()};
    }
    for(unsigned i=0;i<no;++i){
        Record o;
        o.id=r.get<Id>();o.kind=Kind(r.get<unsigned>());o.asset=r.get<Id>();o.target=r.get<Id>();o.name=r.str();
        o.transform={r.vec(),r.vec(),r.get<double>()};o.body={r.vec(),r.get<double>(),r.get<double>()};
        p.scene.objects.push_back(o);
    }
    if(version>=4){
        auto flags=r.get<unsigned>(),count=r.get<unsigned>();
        require(flags<=15 && count<=64,"invalid flow header");
        p.flow.policy={bool(flags&1),bool(flags&2),bool(flags&4),bool(flags&8)};
        p.flow.nodes.clear();
        for(unsigned i=0;i<count;++i) p.flow.nodes.push_back({r.get<unsigned>(),logic::Op(r.get<unsigned>()),
            r.get<unsigned>(),r.get<unsigned>(),r.get<unsigned>(),r.get<double>(),r.get<int>(),r.get<int>()});
    }
    if(version>=5){
        p.light=r.get<unsigned>();auto header=r.get<unsigned>();
        require(header<=1,"bad policy flag");p.bridge_header=header!=0;
    }
    require(r.data.empty(),"trailing package data");
    p.validate(); return p;
}
std::future<Package> load_async(std::filesystem::path file){
    return std::async(std::launch::async,[file=std::move(file)]{return unpack(platform::read_file(file));});
}
}
