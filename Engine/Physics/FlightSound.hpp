#pragma once
#include "FixedWing.hpp"
#include <array>
#include <cstdint>
#include <filesystem>
#include <span>
#include <vector>

namespace ge::audio {
struct MotorState {
    double spool{},boost{},flow{},pan{};
    bool running{};
};
struct Listening {
    int type{},count{};
    std::array<MotorState,4> engine{};
    double speed{};
    bool cabin{},muted{};
    double rain{};
};
Listening listen(const physics::FixedWing&,bool cabin,double rightAxis=1.,bool mute=false);
// All buffers use interleaved signed 16-bit stereo. Call render on one audio thread.
class MotorMixer {
    struct Clip {
        double rate{};
        std::vector<float> mono;
        double next(double& phase,double speed) const;
    };
    struct Motor {
        double thrust{},flame{},spin{},boost{},wind{},low{},whine{},pressure{},hum{},pan{},volume{};
        std::array<double,6> pos{};
        std::uint32_t seed{};
    };
    std::array<Motor,4> voices_{};
    std::array<std::array<Clip,4>,3> spey_;
    struct JetLoops {std::array<Clip,9> clips;bool ready{};};
    std::array<JetLoops,5> jets_;
    bool samples_{};
    int last_=-1;
    double cabin_{},master_{},shower_{};
    std::uint32_t dropSeed_=279419;
    std::array<double,2> filters_{};
public:
    static constexpr int rate=48000;
    bool load_spey(const std::filesystem::path& dir);
    // Exterior, left and right seats. Each perspective is idle, max dry and reheat.
    bool load_jet(int type,const std::array<std::filesystem::path,9>& paths);
    bool has_samples() const{return samples_;}
    void render(const Listening&,std::span<std::int16_t>);
};
}
