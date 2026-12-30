#include "Scene/World.hpp"
#include <atomic>
#include <cmath>
#include <stdexcept>
#include <limits>

namespace ge::scene {
namespace {
std::atomic_uint64_t next_registry{1};
constexpr Field fields[]={
    {1,101,"Transform.position","m",FieldType::vector3,-1e9,1e9,0,true},
    {1,102,"Transform.size","m",FieldType::vector3,.0001,1e6,1,true},
    {1,103,"Transform.yaw","rad",FieldType::scalar,-1e6,1e6,0,true},
    {2,201,"Body.velocity","m/s",FieldType::vector3,-1e5,1e5,0,true},
    {2,202,"Body.mass","kg",FieldType::scalar,0,1e10,0,true},
    {2,203,"Body.strength","N s",FieldType::scalar,0,1e12,0,true},
    {3,301,"Link.target","",FieldType::reference,0,0,0,true},
    {4,401,"Render.asset","",FieldType::asset,0,0,0,true}
};
void bound(double value,const Field& f){
    if(!(value>=f.min && value<=f.max)) throw std::invalid_argument("field outside range: "+std::string(f.name));
}
void bound(Vec3 v,const Field& f){bound(v.x,f);bound(v.y,f);bound(v.z,f);}
}
std::string_view label(Kind kind){
    constexpr std::string_view names[]={"Valley","Bridge","Boulder","Sign","Fragment","Pier"};
    if(unsigned(kind)>=std::size(names)) throw std::invalid_argument("unknown object type");
    return names[unsigned(kind)];
}
std::span<const Field> schema(){return fields;}
void validate(const Record& r){
    label(r.kind);
    if(!r.id || !r.asset || r.name.empty() || r.name.size()>80 || r.name.find_first_of("\r\n")!=std::string::npos)
        throw std::invalid_argument("invalid ID, asset or name");
    bound(r.transform.position,fields[0]);bound(r.transform.size,fields[1]);bound(r.transform.yaw,fields[2]);
    bound(r.body.velocity,fields[3]);bound(r.body.mass,fields[4]);bound(r.body.strength,fields[5]);
    if(r.kind==Kind::boulder && r.body.mass==0) throw std::invalid_argument("boulder requires positive mass");
    if(r.kind==Kind::bridge && r.body.strength==0) throw std::invalid_argument("bridge requires strength");
}
const Record& Snapshot::get(Id id) const {
    for(auto& o:objects) if(o.id==id) return o;
    throw std::out_of_range("unknown stable object: "+std::to_string(id));
}
World::World():registry_(next_registry++){}
World::World(const Snapshot& source):World(){
    for(auto& o:source.objects) spawn(o);
    revision_=source.revision;
}
Entity World::spawn(const Record& r){
    validate(r);
    if(ids_.contains(r.id)) throw std::invalid_argument("duplicate ID "+std::to_string(r.id));
    unsigned i{};
    if(free_.empty()){
        if(slots_.size()>=UINT32_MAX) throw std::length_error("entity limit");
        i=unsigned(slots_.size());slots_.emplace_back();transforms_.emplace_back();bodies_.emplace_back();
    }else{
        i=free_.back(); free_.pop_back();
    }
    Slot& slot=slots_[i];
    slot={r.id,slot.generation,r.kind,r.name,r.asset,r.target};
    ids_[r.id]=i; transforms_[i]=r.transform; bodies_[i]=r.body;
    ++revision_;
    return {i,slot.generation,registry_};
}
bool World::valid(Entity e) const{
    return e.registry==registry_ && e.slot<slots_.size() && slots_[e.slot].id && slots_[e.slot].generation==e.generation;
}
void World::erase(Entity e){
    if(!valid(e)) throw std::out_of_range("stale entity");
    Slot& s=slots_[e.slot]; ids_.erase(s.id); s.id=0;
    if(++s.generation) free_.push_back(e.slot); // retire a slot after generation overflow
    ++revision_;
}
Entity World::find(Id id) const{
    auto it=ids_.find(id);
    if(it==ids_.end()) return {};
    return {it->second,slots_[it->second].generation,registry_};
}
Record World::read(Entity e) const{
    if(!valid(e)) throw std::out_of_range("stale entity");
    const auto& s=slots_[e.slot];
    return {s.id,s.kind,s.name,transforms_[e.slot],bodies_[e.slot],s.asset,s.target};
}
void World::set(Entity e,Transform t,Body b){
    auto r=read(e); r.transform=t; r.body=b; validate(r);
    transforms_[e.slot]=t; bodies_[e.slot]=b; ++revision_;
}
Snapshot World::commit() const{
    Snapshot out{{},revision_};out.objects.reserve(ids_.size());
    for(unsigned i=0;i<slots_.size();++i) if(slots_[i].id) out.objects.push_back(read({i,slots_[i].generation,registry_}));
    return out;
}
}
