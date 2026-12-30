#pragma once
#include <array>
#include <cstdint>
#include <stdexcept>

// Exhibit clock and marks are fictional. Event energy labels are public reference values.
// Independent slots replay from the game clock. No event can trigger another.
namespace ge::physics::exhibit {
inline constexpr unsigned slots=48;
struct Event {
    double progress{}; // local animation clock [0,1)
    bool changed{};
};
struct Reaction {
    std::array<Event,slots> events{};
    unsigned remaining{},products{},stored{},released{};
    std::uint64_t completed{};
    double referenceMeV{}; // approximate energy per event, never a game trigger
    double eventJ() const{return referenceMeV*1.602176634e-13;}
    bool balanced() const{return stored+released==slots;}
};
struct Marker {
    double x{},y{},z{};
    enum class Status { moving,blocked,observed,missed } status{};
};
struct Stream {
    std::array<Marker,slots> markers{};
    unsigned blocked{},observed{},missed{},moving{};
};
Reaction fission(std::uint64_t tick,std::uint32_t seed);
Reaction fusion(std::uint64_t tick,std::uint32_t seed);
Stream transport(std::uint64_t tick,std::uint32_t seed,bool screen,unsigned detectorSlot);

namespace detail {
// 120 ticks per game second. Stagger the independent visual examples.
inline constexpr unsigned period=720;
inline unsigned offset(std::uint32_t seed,unsigned i){
    return ((i*period/(2*slots))+(seed%109))%period;
}
inline Event event(std::uint64_t tick,unsigned start,unsigned change){
    const auto t=(tick%period+start)%period;
    return {double(t)/period,t>=change};
}
inline std::uint64_t count(std::uint64_t tick,unsigned offset,unsigned change){
    const auto elapsed=tick%period+offset;
    return tick/period+(elapsed+period-change)/period-(offset>=change?1:0);
}
}
}
