#include "World/SurfaceWalk.hpp"
#include "Platform/Platform.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <utility>

namespace ge::world::space {
namespace {
constexpr double degrees=std::numbers::pi_v<double>/180.;
constexpr double dt=1./SurfaceWalk::hz;
constexpr double max_slope=1.110612514829193; // tan(48 degrees)
constexpr double sweep_spacing_m=.02,contact_tolerance_m=1.e-7;
constexpr double minimum_height_m=-1000000.;
constexpr auto magic=std::uint32_t{0x4b4c4157};
constexpr auto version=std::uint32_t{1};
constexpr std::size_t save_size=69;
static_assert(std::endian::native==std::endian::little && sizeof(double)==8);

void require(bool condition,const char* reason){
    if(!condition) throw std::invalid_argument(reason);
}

double heading(double value){
    const double angle=std::fmod(value,360.);
    const double wrapped=angle<0?angle+360.:angle;
    return wrapped==360.?0.:wrapped;
}

double longitude(double value){
    const double angle=std::remainder(value,360.);
    return angle==180.?-180.:angle;
}

std::uint32_t checksum(std::span<const std::byte> data){
    std::uint32_t result=2166136261u;
    for(const auto byte:data) result=(result^std::to_integer<std::uint32_t>(byte))*16777619u;
    return result;
}

struct Write {
    std::vector<std::byte> bytes;
    template<class T> void operator()(T value){
        const auto data=std::as_bytes(std::span(&value,1));
        bytes.insert(bytes.end(),data.begin(),data.end());
    }
};

struct Read {
    std::span<const std::byte> bytes;
    template<class T> void operator()(T& value){
        require(bytes.size()>=sizeof(T),"truncated surface walk file");
        std::memcpy(&value,bytes.data(),sizeof(T));
        bytes=bytes.subspan(sizeof(T));
    }
};

template<class IO,class State> void fields(IO& io,State& state){
    io(state.feet.latitude_deg);io(state.feet.longitude_deg);io(state.feet.height_m);
    io(state.vertical_speed_mps);io(state.heading_deg);io(state.pitch_deg);io(state.tick);
}

WalkState decode(std::span<const std::byte> bytes){
    require(bytes.size()==save_size,"invalid surface walk file size");
    Read read{bytes.first(save_size-4)},trailer{bytes.last(4)};
    std::uint32_t kind{},format{},digest{};
    trailer(digest);
    read(kind);read(format);
    require(kind==magic && format==version && checksum(bytes.first(save_size-4))==digest,
        "damaged or incompatible surface walk file");
    WalkState state;
    fields(read,state);
    std::uint8_t flags{};
    read(flags);
    require(flags<=3 && read.bytes.empty(),"invalid surface walk flags");
    state.grounded=(flags&1)!=0;
    state.jump_held=(flags&2)!=0;
    return state;
}

void transport_heading(WalkState& state,const SurfaceFrame& from,const SurfaceFrame& to){
    const double angle=state.heading_deg*degrees;
    const auto direction=from.offset_ecef({std::sin(angle),0.,-std::cos(angle)});
    const double east=math::dot(direction,to.offset_ecef({1.,0.,0.}));
    const double north=math::dot(direction,to.offset_ecef({0.,0.,-1.}));
    state.heading_deg=heading(std::atan2(east,north)/degrees);
}
}

bool WalkState::operator==(const WalkState& other) const{
    return feet.latitude_deg==other.feet.latitude_deg && feet.longitude_deg==other.feet.longitude_deg &&
        feet.height_m==other.feet.height_m && vertical_speed_mps==other.vertical_speed_mps &&
        heading_deg==other.heading_deg && pitch_deg==other.pitch_deg && tick==other.tick &&
        grounded==other.grounded && jump_held==other.jump_held;
}

SurfaceWalk::SurfaceWalk(GroundQuery terrain,Geodetic feet,double heading_deg,double pitch_deg):ground_(std::move(terrain)){
    require(bool(ground_) && std::isfinite(heading_deg) && std::isfinite(pitch_deg),"invalid surface walk spawn");
    static_cast<void>(to_ecef(feet));
    feet.longitude_deg=longitude(feet.longitude_deg);
    const auto surface=ground(feet);
    require(surface.land,"surface walk spawn requires land");
    const bool grounded=feet.height_m<=surface.meters;
    if(grounded) feet.height_m=surface.meters;
    state_={feet,0.,heading(heading_deg),std::clamp(pitch_deg,-89.,89.),0,grounded,false};
}

Ground SurfaceWalk::ground(Geodetic point) const{
    const auto surface=ground_(point.latitude_deg,point.longitude_deg);
    require(std::isfinite(surface.meters) && surface.meters>=minimum_height_m,"invalid surface height");
    return surface;
}

void SurfaceWalk::verify(const WalkState& state) const{
    static_cast<void>(to_ecef(state.feet));
    require(state.feet.longitude_deg>=-180. && state.feet.longitude_deg<180. &&
        state.heading_deg>=0 && state.heading_deg<360. && state.pitch_deg>=-89. && state.pitch_deg<=89. &&
        std::isfinite(state.vertical_speed_mps) && state.vertical_speed_mps<=jump_speed_mps,
        "invalid surface walk coordinates or motion");
    const auto surface=ground(state.feet);
    require(surface.land && state.feet.height_m>=surface.meters &&
        (!state.grounded || (state.vertical_speed_mps==0 && state.feet.height_m==surface.meters)),
        "surface walk state does not fit the loaded terrain");
}

void SurfaceWalk::look(double heading_delta_deg,double pitch_delta_deg){
    require(std::isfinite(heading_delta_deg) && std::isfinite(pitch_delta_deg),"invalid surface walk view change");
    state_.heading_deg=heading(state_.heading_deg+std::fmod(heading_delta_deg,360.));
    state_.pitch_deg=std::clamp(state_.pitch_deg+pitch_delta_deg,-89.,89.);
}

void SurfaceWalk::step(WalkState& state,WalkInput input) const{
    auto surface=ground(state.feet);
    require(surface.land && state.feet.height_m>=surface.meters,"surface walk terrain changed beneath the avatar");
    if(state.grounded && state.feet.height_m!=surface.meters) state.grounded=false;
    if(input.jump && !state.jump_held && state.grounded){
        state.grounded=false;
        state.vertical_speed_mps=jump_speed_mps;
    }
    state.jump_held=input.jump;

    const double magnitude=std::hypot(input.forward,input.right);
    const double distance=walk_speed_mps*dt*std::min(magnitude,1.);
    const int pieces=static_cast<int>(std::ceil(distance/sweep_spacing_m));
    if(pieces){
        const double length=distance/pieces,step_scale=length/magnitude;
        for(int i=0;i<pieces;++i){
            const double angle=state.heading_deg*degrees,sine=std::sin(angle),cosine=std::cos(angle);
            const SurfaceFrame start(state.feet);
            auto target=from_ecef(start.to_ecef({step_scale*(sine*input.forward+cosine*input.right),0.,
                step_scale*(-cosine*input.forward+sine*input.right)}));
            const auto next=ground(target);
            if(!next.land || (!state.grounded && next.meters>state.feet.height_m)) break;
            if(state.grounded){
                const double rise=next.meters-surface.meters;
                const double slope=length*max_slope+contact_tolerance_m;
                if(rise>slope) break;
                if(rise>=-slope) state.feet.height_m=next.meters;
                else state.grounded=false;
            }
            target.height_m=state.feet.height_m;
            transport_heading(state,start,SurfaceFrame(target));
            state.feet=target;
            surface=next;
        }
    }

    if(!state.grounded){
        state.feet.height_m+=state.vertical_speed_mps*dt-.5*gravity_mps2*dt*dt;
        state.vertical_speed_mps-=gravity_mps2*dt;
        if(state.feet.height_m<=surface.meters){
            state.feet.height_m=surface.meters;
            state.vertical_speed_mps=0.;
            state.grounded=true;
        }
    }
    ++state.tick;
}

void SurfaceWalk::advance(WalkInput input,std::uint32_t ticks){
    require(std::abs(input.forward)<=1 && std::abs(input.right)<=1,"invalid surface walk input");
    require(ticks<=std::numeric_limits<std::uint64_t>::max()-state_.tick,"surface walk clock overflow");
    if(!ticks) return;
    auto next=state_;
    for(std::uint32_t i=0;i<ticks;++i) step(next,input);
    verify(next);
    state_=next;
}

std::vector<std::byte> SurfaceWalk::save() const{
    verify(state_);
    Write write;
    write.bytes.reserve(save_size);
    write(magic);write(version);fields(write,state_);
    write(static_cast<std::uint8_t>((state_.grounded?1:0)|(state_.jump_held?2:0)));
    write(checksum(write.bytes));
    return std::move(write.bytes);
}

void SurfaceWalk::restore(std::span<const std::byte> bytes){
    const auto next=decode(bytes);
    verify(next);
    state_=next;
}

void SurfaceWalk::save_file(const std::filesystem::path& path) const{
    const auto bytes=save();
    if(std::filesystem::exists(path)) static_cast<void>(decode(platform::read_file(path,save_size)));
    platform::replace_file(path,bytes);
}

void SurfaceWalk::load_file(const std::filesystem::path& path){restore(platform::read_file(path,save_size));}
}
