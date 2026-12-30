#pragma once
#include "World/Atlas.hpp"
#include <cstdint>
#include <functional>

namespace ge::world::space {
using GroundQuery=std::function<Ground(double latitude_deg,double longitude_deg)>;

struct WalkInput {
    double forward{},right{};
    bool jump{};
};

struct WalkState {
    Geodetic feet;
    double vertical_speed_mps{},heading_deg{},pitch_deg{};
    std::uint64_t tick{};
    bool grounded{},jump_held{};
    bool operator==(const WalkState& other) const;
};

class SurfaceWalk {
    GroundQuery ground_;
    WalkState state_;
    [[nodiscard]] Ground ground(Geodetic point) const;
    void verify(const WalkState&) const;
    void step(WalkState&,WalkInput) const;
public:
    static constexpr unsigned hz=120;
    static constexpr double walk_speed_mps=4.5,jump_speed_mps=5.,gravity_mps2=9.81;

    // A spawn below the sampled land surface is raised to safe ground contact.
    explicit SurfaceWalk(GroundQuery terrain,Geodetic feet,double heading_deg=0.,double pitch_deg=0.);
    [[nodiscard]] const WalkState& state() const{return state_;}
    void look(double heading_delta_deg,double pitch_delta_deg);
    void advance(WalkInput input={},std::uint32_t ticks=1);

    [[nodiscard]] std::vector<std::byte> save() const;
    void restore(std::span<const std::byte> bytes);
    void save_file(const std::filesystem::path& path) const;
    void load_file(const std::filesystem::path& path);
};
}
