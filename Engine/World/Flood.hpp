#pragma once
#include "Physics/Shallow.hpp"
#include "Logic/Numerics.hpp"
#include "Physics/Lab.hpp"
#include "Assets/SceneIO.hpp"
namespace ge::world {
struct Debris {
    unsigned id{};
    math::Vec3 p{},v{};
    double angle{},spin{};
    bool operator==(const Debris&) const=default;
};
struct FloodState {
    unsigned tick{},breach{},arrival{},fracture{},events{};
    bool diverted{},road{},local_break{};
    double panel_impulse{},bridge_impulse{},force{},max_force{},max_depth{},max_level{},max_area{};
    double drag_x{},drag_z{},exchange_error{};
    logic::Variables variables{};
    physics::water::Balance balance;
    std::vector<Debris> debris;
    bool operator==(const FloodState&) const=default;
};
struct Transfer {
    double volume{},momentum{},terrain{},ms{};
    std::size_t grid_bytes{};
};
struct FloodBudget {
    double relative_water{},zone{},mud{},momentum{},coupling{},soil_zone{};
    bool valid() const;
};
class Flood {
    double strength_{},initial_bed_{};
    std::array<double,3> initial_soil_{};
    scene::Id bridge_{};
    logic::Graph graph_;
    logic::Program program_;
    unsigned sample_start_{},lastTick_{};
    num::Graph samples_{1,1./120.,{
        {"bridge.depth",num::Op::input,num::metre},
        {"bridge.limit",num::Op::input,num::metre},
        {"bridge.duration",num::Op::duration,num::second,{0,1}}
    }};
    physics::Mode mode_;
    FloodState state_;
    physics::water::Grid grid_;
    physics::water::Frame frame_;
    Transfer last_;
    bool paused_=true;
    bool scheduled_=false;
    std::uint64_t revision_{};
    void invalidate_geometry();
    unsigned alarms_{};
    void couple(double dt);
    void break_dam();
    void break_bridge(bool local);
    void verify() const;
public:
    static constexpr unsigned hz=120,duration=1440;
    static constexpr double water=1920.,panel_limit=280000.;
    explicit Flood(const assets::Package& package,bool divert=false,physics::Mode mode=physics::Mode::realtime,unsigned lastTick=duration);
    unsigned sample_start() const{return sample_start_;}
    const auto& depth_time() const{return samples_.read(2).stats;}
    auto mode() const{return mode_;}
    bool paused() const{return paused_;}
    bool scheduled() const{return scheduled_;}
    void schedule();
    std::uint64_t revision() const{return revision_;}
    void pause(bool value){paused_=value;}
    const auto& state() const{return state_;}
    const auto& grid() const{return grid_;}
    const auto& frame() const{return frame_;}
    const auto& transfer() const{return last_;}
    double strength() const{return strength_;}
    double damage() const;
    double gate() const;
    unsigned alarms() const{return alarms_;}
    bool traversable() const{return !state_.fracture && !state_.road;}
    bool advance(bool local=true,physics::Fault conversion=physics::Fault::none,
                 physics::water::Audit* audit=nullptr);
    bool change(physics::Mode target,physics::Fault fault=physics::Fault::none);
    FloodBudget check() const;
    std::vector<std::byte> save() const;
    void restore(std::span<const std::byte> bytes);
    void save_file(const std::filesystem::path& file) const;
    void load_file(const std::filesystem::path& file);
};
}
