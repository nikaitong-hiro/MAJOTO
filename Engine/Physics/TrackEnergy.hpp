#pragma once
#include "TrackContact.hpp"

namespace ge::physics {
// Joules over one or several solver calls. Tracks and the chassis share a single
// energy boundary. Chassis air/slope loads and belt air loads are external inputs.
struct TrackEnergy {
    std::array<double,2> motor{},brake{};
    double external{},slip{},rolling{},stop{},delta{};
    double residual()const{
        return motor[0]+motor[1]+external-brake[0]-brake[1]-slip-rolling-stop-delta;
    }
    static TrackEnergy measure(const TrackWork& work,const std::array<double,2>& drive,
                               const std::array<double,2>& environment={},double removedJ=0.);
    void add(const TrackEnergy& sample,double fraction=1.);
};

// Report energies over fixed 200 ms of simulation time, including zero-load
// periods. A sample straddling a boundary contributes to both windows.
class TrackMeter {
    TrackEnergy partial_{},last_{},total_{};
    double elapsed_{};
    bool ready_{};
public:
    static constexpr double period=.2;
    void record(const TrackEnergy& sample,double seconds);
    bool ready()const{return ready_;}
    const TrackEnergy& window()const{return last_;}
    const TrackEnergy& total()const{return total_;}
};
}
