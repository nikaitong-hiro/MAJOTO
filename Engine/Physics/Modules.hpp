#pragma once
#include <algorithm>
#include <array>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

// Descriptors are shared with cmake/PhysicsModules.cmake. No device, state or
// solver is constructed here. Resolve on configuration changes, never per tick.
namespace ge::modules {
using Id=std::string;
using Ids=std::set<Id,std::less<>>;
struct Descriptor {
    std::string_view id,revision,requiresIds,optional,tiers;
    int schema;
    std::string_view test,source;
};
inline constexpr Descriptor catalog[]={
#define MAJOTO_MODULE(...) {__VA_ARGS__},
#include "Modules.def"
#undef MAJOTO_MODULE
};
inline const Descriptor& describe(std::string_view id){
    for(auto& d:catalog)if(d.id==id)return d;
    throw std::invalid_argument("unknown physics module: "+Id(id));
}
inline Ids parse(std::string_view csv){
    Ids out;
    if(!csv.empty())for(;;){
        auto end=csv.find(',');
        auto name=csv.substr(0,end);
        describe(name);out.emplace(name);
        if(end==csv.npos)break;
        csv.remove_prefix(end+1);
    }
    return out;
}
inline std::string list(const Ids& ids){
    std::string s;
    for(const auto& id:ids){if(!s.empty())s+=',';s+=id;}
    return s;
}
struct Package {
    Ids requested,automatic,excluded,compiled;
};
// Internal linkage keeps each consumer tied to its own CMake target.
#ifdef MAJOTO_COMPILED_IDS
[[maybe_unused]] static Package package(){
    return {parse(MAJOTO_REQUESTED_IDS),parse(MAJOTO_AUTOMATIC_IDS),
            parse(MAJOTO_EXCLUDED_IDS),parse(MAJOTO_COMPILED_IDS)};
}
#endif
enum class Level { project,scene,region,object,device };
inline constexpr std::array<std::string_view,5> levels={"project","scene","region","object","device"};
enum class Choice { inherit,on,off };
struct Settings {
    std::array<std::map<Id,Choice>,levels.size()> layers;
    void set(Level level,const Id& id,Choice value){
        describe(id);
        auto& layer=layers.at(static_cast<size_t>(level));
        if(value==Choice::inherit)layer.erase(id);else layer[id]=value;
    }
};
struct Result {
    Ids enabled,requests;
    std::map<Id,Level> origins;
    std::map<Id,std::vector<std::string>> reasons;
    bool has(std::string_view name)const{return enabled.contains(name);}
    std::string report(const Package& pack)const{
        auto text="requested="+list(pack.requested)+"\nautomatic="+list(pack.automatic)+
            "\nexcluded="+list(pack.excluded)+"\ncompiled="+list(pack.compiled)+"\nenabled="+list(enabled)+"\n";
        for(const auto& [id,scope]:origins)
            text+="source."+id+"="+std::string(levels[size_t(scope)])+(requests.contains(id)?" on":has(id)?" off (required)":" off")+"\n";
        for(const auto& [id,paths]:reasons)for(const auto& path:paths)text+="via."+id+"="+path+"\n";
        return text;
    }
};
// "off" removes a local request. A hard prohibition belongs to Package::excluded.
// Start over from effective roots so an orphaned dependency never sticks.
inline Result resolve(const Package& pack,const Settings& settings,const Ids& mandatory={}){
    Result out;
    Ids roots=pack.requested;
    for(const auto& id:roots)out.origins[id]=Level::project;
    for(size_t i=0;i<levels.size();++i)for(const auto& [id,value]:settings.layers[i]){
        if(value==Choice::inherit)continue;
        out.origins[id]=Level(i);
        if(value==Choice::on)roots.insert(id);else roots.erase(id);
    }
    out.requests=roots;
    Ids stack;
    auto visit=[&](auto&& self,const Id& id,const std::string& prefix)->void {
        const auto& d=describe(id);
        const auto path=prefix+" -> "+id;
        auto fail=[&](const char* why){
            throw std::invalid_argument(path+": "+why+" (test "+Id(d.test)+")");
        };
        if(pack.excluded.contains(id))fail("excluded from project");
        if(!pack.compiled.contains(id))fail("not compiled in this package");
        if(!stack.emplace(id).second)fail("circular dependency");
        out.enabled.insert(id);
        out.reasons[id].push_back(path);
        for(const auto& dep:parse(d.requiresIds))self(self,dep,path);
        stack.erase(id);
    };
    for(const auto& id:roots)visit(visit,id,Id(levels[size_t(out.origins.at(id))]));
    for(const auto& id:mandatory)visit(visit,id,"host");
    return out;
}
}
