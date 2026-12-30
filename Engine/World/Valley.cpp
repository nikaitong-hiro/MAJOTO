#include "World/Valley.hpp"
#include "Platform/Platform.hpp"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace ge::world {
using namespace scene;
using namespace physics;
namespace {
int side(Vec3 p){return p.x<0?0:1;}
void require(bool b,const char* what){
    if(!b) throw std::invalid_argument(what);
}
unsigned checksum(std::string_view s){
    unsigned x=2166136261u;
    for(unsigned char c:s) x=(x^c)*16777619u;
    return x;
}
void write_body(std::ostream& out,Id id,const Particle& p){
    out<<id<<' '<<p.p.x<<' '<<p.p.y<<' '<<p.p.z<<' '<<p.v.x<<' '<<p.v.y<<' '<<p.v.z
       <<' '<<p.angle<<' '<<p.spin<<' '<<p.resting<<'\n';
}
void read_body(std::istream& in,Id id,Particle& p){
    Id key{};
    in>>key>>p.p.x>>p.p.y>>p.p.z>>p.v.x>>p.v.y>>p.v.z>>p.angle>>p.spin>>p.resting;
    require(bool(in) && id==key && math::length(p.p)<=1e9 && math::length(p.v)<=1e5 && p.resting<=24
        && std::isfinite(p.angle) && std::isfinite(p.spin),"invalid body delta");
}
}
Valley::Valley(const Snapshot& source,Rules flags,logic::Graph flow):
    definition_(source),flow_(std::move(flow)),program_(flow_),state_(initial(source)),rules(flags){
    owner_=side(state_.rock.p);
    player_x_=-.445*state_.bridge.deck.size.x;
    for(auto& r:source.objects) require(r.id<fragment(0),"object uses reserved fragment ID range");
    enter();
}
Id Valley::fragment(unsigned i) const{return 0xffff000000000000ull+i;}
void Valley::preload(){
    for(auto& cell:cells_) if(cell.stage==CellStage::absent){
        cell.stage=CellStage::preloaded;
        cell.revision=clock_;
    }
}
void Valley::enter(){
    if(present_) return;
    preload();
    for(auto& c:cells_) c.stage=CellStage::ready;
    present_=true;
    for(auto& o:definition_.objects) live_.spawn(o);
    synchronize();
}
void Valley::leave(){
    if(!present_) return;
    for(auto& o:live_.commit().objects) live_.erase(live_.find(o.id));
    for(auto& c:cells_){c.owners.clear();c.stage=CellStage::absent;c.revision=clock_;}
    present_=false;
}
void Valley::synchronize(){
    if(!present_) return;
    player_x_=walk(player_x_,0);
    for(auto& c:cells_){c.owners.clear();c.revision=clock_;}
    for(auto& o:definition_.objects){
        auto r=o;
        if(r.id==state_.rock_id){
            r.transform.position=state_.rock.p;
            r.body.velocity=state_.rock.v;
            live_.set(live_.find(r.id),r.transform,r.body);
        }
        cells_[side(r.transform.position)].owners.push_back(r.id);
    }
    if(!state_.broken) return;
    auto material=definition_.get(state_.bridge.id).asset;
    for(unsigned i=0;i<state_.boards.size();++i){
        const auto& b=state_.boards[i];
        Record r{fragment(i),Kind::fragment,"Plank "+std::to_string(i),{b.p,plank_size(state_.bridge),b.angle},
                 {b.v,23,0},material,state_.bridge.id};
        auto e=live_.find(r.id);
        if(live_.valid(e)) live_.set(e,r.transform,r.body);else live_.spawn(r);
        cells_[side(b.p)].owners.push_back(r.id);
    }
}
Snapshot Valley::snapshot() const{
    auto out=live_.commit();out.revision=clock_;
    // Reused entity slots can differ after streaming. Keep depth ties and event consumers independent of slot order.
    std::ranges::sort(out.objects,{},&Record::id);
    return out;
}
double Valley::walk(double from,double meters) const {
    if(!present_) return from;
    const double extent=state_.bridge.deck.size.x;
    const double end=extent*.48,stop=extent*.342;
    if(traversable()) return std::clamp(from+meters,-end,end);
    return from<0?std::clamp(from+meters,-end,-stop):std::clamp(from+meters,stop,end);
}
animation::Walker Valley::player() const{
    auto& deck=state_.bridge.deck;
    auto to_world=math::Quaternion::axis_angle({0,1,0},deck.yaw);
    auto root=deck.position+to_world.rotate({player_x_,deck.size.y*.5,0});
    return {root,deck.yaw,stride_,blend_};
}
void Valley::move_player(double meters,double seconds){
    if(!present_) return;
    if(!(seconds>=0 && seconds<=1 && std::isfinite(meters))) throw std::invalid_argument("invalid motion");
    auto next=walk(player_x_,meters);
    // Sweep the upright controller along the bridge route against the current sphere.
    auto capsule=player().collider();
    auto& deck=state_.bridge.deck;
    auto rock=math::Quaternion::axis_angle({0,1,0},-deck.yaw).rotate(state_.rock.p-deck.position);
    auto separation=state_.rock.p.y-std::clamp(state_.rock.p.y,capsule.lower.y,capsule.upper.y);
    double r=capsule.radius+state_.radius;
    double radius2=r*r-separation*separation-rock.z*rock.z;
    if(radius2>0){
        double clearance=std::sqrt(radius2);
        if(player_x_<=rock.x) next=std::min(next,rock.x-clearance);
        else next=std::max(next,rock.x+clearance);
        next=walk(player_x_,next-player_x_);
    }
    double displacement=next-player_x_;
    stride_+=displacement;player_x_=next;
    double speed=std::abs(displacement)>1.e-9?1.:0.;
    blend_+=std::clamp(speed-blend_,-seconds*9.,seconds*9.);
}
void Valley::tick(Context context){
    ++clock_;
    if(context!=Context::local && (rules.require_player ||
        (context==Context::remote && !rules.remote) || (context==Context::offline && !rules.offline))) return;
    auto contact=solver_.integrate(state_,{delta});
    ++step_;
    int next=side(state_.rock.p);
    if(next!=owner_){
        if(present_) require(cells_[next].collision_ready(),"destination collision unavailable");
        owner_=next; ++handoffs_;
    }
    if(contact.fracture && !history_.tick){
        history_={clock_,state_.bridge.id,contact.impulse,context};
        execution_=program_.run({contact.impulse,state_.bridge.limit,context==Context::local},execution_.variables);
        route_closed_=execution_.close;
        if(execution_.alarm && context==Context::local) ++alarms_;
    }
}
void Valley::advance(std::uint64_t ticks,bool offline){
    if(ticks>hz*86400ull || UINT64_MAX-clock_<ticks) throw std::invalid_argument("invalid advance interval");
    auto context=offline?Context::offline:present_?Context::local:Context::remote;
    if(offline && !rules.offline) return;
    for(std::uint64_t i=0;i<ticks;++i) tick(context);
    if(ticks) synchronize();
}
void Valley::update(double seconds){
    if(!(seconds>=0 && seconds<=1)) throw std::invalid_argument("invalid elapsed seconds");
    accumulator_+=seconds;
    auto n=std::uint64_t(std::floor(accumulator_*hz+1.e-10));
    accumulator_=std::max(0.,accumulator_-n*delta);
    if(n) advance(n);
}
void Valley::validate() const{
    require(clock_>=step_ && history_.tick<=clock_ && handoffs_<=step_ && owner_==side(state_.rock.p),
            "invalid simulation clocks or owner");
    require(state_.broken==(history_.tick!=0) && (!route_closed_ || state_.broken),"inconsistent road delta");
    require(state_.peak_impulse>=0 && std::isfinite(state_.peak_impulse),"invalid peak impulse");
    if(state_.broken)
        require(history_.source==state_.bridge.id && history_.impulse>state_.bridge.limit &&
                history_.impulse<=state_.peak_impulse,"invalid bridge event");
    else require(!history_.source && !history_.impulse,"stray fracture event");
}
std::string Valley::save() const{
    if(!rules.persistent && step_){
        Valley clean(definition_,rules,flow_);
        clean.clock_=clock_;
        return clean.save();
    }
    validate();
    std::ostringstream out;
    out<<std::setprecision(17)<<"GE_SAVE 4\n";
    out<<state_.bridge.id<<' '<<state_.bridge.limit<<' '<<state_.mass<<' '<<state_.radius<<'\n';
    out<<rules.remote<<' '<<rules.offline<<' '<<rules.persistent<<' '<<rules.require_player<<'\n';
    out<<clock_<<' '<<step_<<' '<<handoffs_<<' '<<owner_<<' '<<route_closed_<<' '
       <<state_.broken<<' '<<state_.peak_impulse<<'\n';
    out<<history_.tick<<' '<<history_.source<<' '<<history_.impulse<<' '<<unsigned(history_.context)<<'\n';
    out<<player_x_<<' '<<stride_<<' '<<blend_<<'\n';
    for(auto var:execution_.variables) out<<var<<' ';
    out<<'\n';
    write_body(out,state_.rock_id,state_.rock);
    if(state_.broken) for(unsigned i=0;i<state_.boards.size();++i) write_body(out,fragment(i),state_.boards[i]);
    auto payload=out.str();
    return payload+"END "+std::to_string(checksum(payload))+"\n";
}
void Valley::restore(std::string_view text){
    // Read into a separate world. The active session is untouched until all checks succeed.
    std::istringstream in{std::string(text)};
    std::string header;
    int version{};
    in>>header>>version;
    require(header=="GE_SAVE" && version>=1 && version<=4,"unsupported save version");
    Valley tmp(definition_,rules,flow_);
    auto& s=tmp.state_;
    Id bid{};
    if(version==1){
        // Old replay saves contained only the two stable IDs and the fixed-step index.
        Id rock{}; std::uint64_t n{};
        in>>bid>>rock>>n;
        require(bool(in) && bid==s.bridge.id && rock==s.rock_id && n<=hz*60u,"bad legacy save");
        tmp.advance(n);
    }else{
        double limit{},mass{},radius{};
        in>>bid>>limit>>mass>>radius;
        require(bid==s.bridge.id && limit==s.bridge.limit && mass==s.mass && radius==s.radius,"incompatible bridge or boulder");
        in>>tmp.rules.remote>>tmp.rules.offline>>tmp.rules.persistent>>tmp.rules.require_player;
        in>>tmp.clock_>>tmp.step_>>tmp.handoffs_>>tmp.owner_>>tmp.route_closed_>>s.broken>>s.peak_impulse;
        unsigned where{};
        auto& event=tmp.history_;
        in>>event.tick>>event.source>>event.impulse>>where;
        require(where<=unsigned(Context::offline),"bad event context");
        event.context=Context(where);
        if(version>=3){
            in>>tmp.player_x_>>tmp.stride_>>tmp.blend_;
            require(bool(in) && std::abs(tmp.player_x_)<=s.bridge.deck.size.x*.48 &&
                std::isfinite(tmp.stride_) && tmp.blend_>=0 && tmp.blend_<=1,"invalid character state");
        }
        if(version>=4) for(auto& var:tmp.execution_.variables){
            require(bool(in>>var) && std::isfinite(var),"invalid node variable");
        }
        read_body(in,s.rock_id,s.rock);
        if(s.broken) for(unsigned i=0;i<s.boards.size();++i) read_body(in,tmp.fragment(i),s.boards[i]);
        std::string end;
        unsigned expected{};
        in>>end>>expected;
        auto pos=text.rfind("END ");
        require(bool(in) && end=="END" && pos!=text.npos && checksum(text.substr(0,pos))==expected,"save checksum mismatch");
    }
    std::string extra;
    require(!(in>>extra),"unexpected save data");
    tmp.alarms_=0; // Restoring history must not publish a new event.
    tmp.validate();
    tmp.synchronize();
    if(!present_) tmp.leave();
    *this=std::move(tmp);
}
void Valley::save_file(const std::filesystem::path& file) const{
    auto bytes=save();
    Valley verification(definition_,rules,flow_);
    verification.restore(bytes);
    platform::replace_file(file,std::as_bytes(std::span(bytes)));
}
void Valley::load_file(const std::filesystem::path& file){
    auto bytes=platform::read_file(file,16384);
    restore(std::string_view(reinterpret_cast<const char*>(bytes.data()),bytes.size()));
}
}
