#include "World/Flood.hpp"
#include "Platform/Platform.hpp"
#include <bit>
#include <cmath>
#include <cstring>
#include <stdexcept>
namespace ge::world {
namespace {
static_assert(std::endian::native==std::endian::little);
constexpr unsigned magic=0x33444c46u; // FLD3 persists the numerical graph separately.
constexpr unsigned legacy=0x32444c46u; // FLD2 includes per-partition sediment and automation.
void guard(bool ok){if(!ok) throw std::invalid_argument("dam save is damaged or incompatible");}
unsigned checksum(std::span<const std::byte> bytes){
    unsigned v=2166136261u;
    for(auto b:bytes) v=(v^std::to_integer<unsigned>(b))*16777619u;
    return v;
}
struct Write {
    std::vector<std::byte> buffer;
    template<class T>void operator()(const T& value){
        if constexpr(std::is_same_v<T,bool>) (*this)(unsigned(value));
        else{
            static_assert(std::is_arithmetic_v<T>);
            auto p=reinterpret_cast<const std::byte*>(&value);
            buffer.insert(buffer.end(),p,p+sizeof(T));
        }
    }
};
struct Read {
    std::span<const std::byte> input;
    template<class T>void operator()(T& value){
        if constexpr(std::is_same_v<T,bool>){
            unsigned n{};(*this)(n);guard(n<=1);value=bool(n);
        }else{
            static_assert(std::is_arithmetic_v<T>);
            guard(input.size()>=sizeof(T));
            std::memcpy(&value,input.data(),sizeof(T));input=input.subspan(sizeof(T));
            if constexpr(std::is_floating_point_v<T>) guard(std::isfinite(value));
        }
    }
};
unsigned signature(const logic::Graph& graph){
    Write out;
    auto& p=graph.policy;
    out(p.remote);out(p.offline);out(p.persistent);out(p.require_player);
    for(auto& n:graph.nodes){out(n.id);out(unsigned(n.op));out(n.slot);out(n.next);out(n.otherwise);out(n.value);}
    return checksum(out.buffer);
}
template<class IO,class State>
void fields(IO& io,State& s){
    io(s.tick);io(s.breach);io(s.arrival);io(s.fracture);io(s.events);io(s.road);io(s.local_break);
    io(s.panel_impulse);io(s.bridge_impulse);io(s.force);io(s.max_force);
    io(s.max_depth);io(s.max_level);io(s.max_area);io(s.drag_x);io(s.drag_z);io(s.exchange_error);
    for(auto& value:s.variables) io(value);
    auto& b=s.balance;
    io(b.gate);io(b.seam);io(b.external_x);io(b.external_z);io(b.removed);io(b.settled);
    io(b.gate_sediment);io(b.seam_sediment);
    unsigned count=unsigned(s.debris.size());io(count);
    if constexpr(std::is_same_v<IO,Read>){guard(count<=16);s.debris.resize(count);}
    for(auto& d:s.debris){
        io(d.id);io(d.p.x);io(d.p.y);io(d.p.z);io(d.v.x);io(d.v.y);io(d.v.z);io(d.angle);io(d.spin);
    }
}
template<class IO,class T>
void history(IO& io,T& span){
    io(span.tick);io(span.first);io(span.total);io(span.run);io(span.longest);io(span.peak);
}
template<class IO,class Cell>
void column(IO& io,Cell& c){io(c.h);io(c.qx);io(c.qz);io(c.s);io(c.bed);}
}
std::vector<std::byte> Flood::save() const{
    verify();
    Write out;
    out.buffer.reserve(2048+40*grid_.cells().size());
    out(magic);out(bridge_);out(strength_);out(signature(graph_));
    out(state_.diverted);out(mode_==physics::Mode::precision);
    fields(out,state_);
    out(scheduled_);
    for(auto& c:grid_.cells()) column(out,c);
    out(samples_.state().revision);out(sample_start_);history(out,depth_time());
    out(checksum(out.buffer));
    return std::move(out.buffer);
}
void Flood::restore(std::span<const std::byte> bytes){
    guard(bytes.size()>=32 && bytes.size()<=400000);
    Read input{bytes.first(bytes.size()-4)},tail{bytes.last(4)};
    unsigned digest{},tag{},graph{};tail(digest);
    guard(digest==checksum(input.input));
    scene::Id id{};double force{};bool cut{},fine{};
    input(tag);input(id);input(force);input(graph);input(cut);input(fine);
    guard((tag==magic || tag==legacy) && id==bridge_ && force==strength_ && graph==signature(graph_));
    auto next=*this;
    next.mode_=fine?physics::Mode::precision:physics::Mode::realtime;
    next.grid_=physics::water::channel(fine,cut);
    next.initial_bed_=next.grid_.measure().bed;
    next.initial_soil_=next.grid_.measure().soil;
    auto& s=next.state_;s.diverted=cut;
    fields(input,s);
    input(next.scheduled_);
    if(next.scheduled_) guard(fine==(s.tick>=240 && (!s.fracture || s.tick<s.fracture+12)));
    for(int j=0;j<next.grid_.nz();++j) for(int i=0;i<next.grid_.nx();++i){
        auto& c=next.grid_.at(i,j);column(input,c);
        guard(c.h>=0 && c.h<100 && c.bed>=-.321 && c.bed<100 && c.s>=0 && c.s<50 &&
            std::abs(c.qx)+std::abs(c.qz)<=c.h*60+1.e-8);
    }
    num::Span depth;
    auto data=next.samples_.state();
    next.sample_start_=s.tick; // FLD2 has no per-step history. Start a labelled partial interval.
    if(tag==magic){
        input(data.revision);input(next.sample_start_);history(input,depth);
    }
    data.tick=depth.tick;
    data.cells[2].stats=depth;
    data.cells[2].x=double(depth.total)*data.dt;
    data.cells[0].x=next.grid_.measure().depth;data.cells[1].x=.10;
    guard(!next.samples_.restore(data));
    guard(input.input.empty());
    next.frame_=next.grid_.measure();next.verify();
    next.paused_=true;next.alarms_=0;next.last_={};next.invalidate_geometry();
    *this=std::move(next);
}
void Flood::save_file(const std::filesystem::path& path) const{
    auto bytes=save();auto copy=*this;copy.restore(bytes);
    platform::replace_file(path,bytes);
}
void Flood::load_file(const std::filesystem::path& path){restore(platform::read_file(path,400000));}
}
