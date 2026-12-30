#pragma once
#include "GasFlow.hpp"
#include "Core/Math.hpp"
#include <array>

namespace ge::physics {
// Stationary, Cartesian, finite volume in SI. Vector quantities are in lab axes.
// The default reference for torques is the origin. A gauge pressure is used
// on *every* face in the momentum equation only, including floor contacts.
class GasVolume {
public:
    using V=math::Vec3;
    using I=std::array<int,3>;
    struct Gas {double rho{};V v{};double p{};};
    struct Amount {
        double mass{};V momentum{};double energy{};
        Amount operator+(Amount b)const{return {mass+b.mass,momentum+b.momentum,energy+b.energy};}
        Amount operator-(Amount b)const{return {mass-b.mass,momentum-b.momentum,energy-b.energy};}
        Amount operator*(double t)const{return {mass*t,momentum*t,energy*t};}
    };
    enum class Edge { sealed,periodic,open,ground };
    // Standard keeps historical HLLC. Interior scales the normal velocity jump
    // only on gas/gas faces. Mirrored extends that experiment to slip and solid walls.
    enum class Reconstruction { standard, interior, mirrored };
    struct Setup {
        I cells;
        double dx;
        Gas air;
        Edge edge;
        V pivot{};
        double mu{}; // constant dynamic viscosity in Pa s, 0 for inviscid
        double conductivity{}; // W/(m K)
        double wallKelvin{}; // obstacle only, 0 for insulated
        bool parallel=true;
        Reconstruction reconstruction=Reconstruction::standard;
    };
    struct Loads {
        V pressure{},viscous{},torque{};
        double watts{}; // positive out of the gas, into the stationary solid
        // Diagnostic decompositions, already included in pressure. Positive/negative
        // refer to the gas cell's outward normal on each Cartesian axis.
        V faceAdjust{},positiveFaces{},negativeFaces{};
        V force()const{return pressure+viscous;}
        Loads operator+(Loads b)const{return {pressure+b.pressure,viscous+b.viscous,torque+b.torque,watts+b.watts,faceAdjust+b.faceAdjust,positiveFaces+b.positiveFaces,negativeFaces+b.negativeFaces};}
        Loads operator*(double t)const{return {pressure*t,viscous*t,torque*t,watts*t,faceAdjust*t,positiveFaces*t,negativeFaces*t};}
    };
    struct Stats {
        std::uint64_t steps{},retries{};
        double time{},dt{},courant{};
        Amount boundaryIn{};
        Loads last{},integrated{};
    };
    GasVolume(Setup,std::span<const Gas> field={},std::span<const std::uint8_t> solid={});
    const Setup& config()const{return setup_;}
    const Stats& stats()const{return stats_;}
    bool solid(I)const;
    Gas gas(I)const;
    static double temperature(const Gas& q){return q.p/(q.rho*GasFlow::R);}
    static double mach(const Gas& q);
    Amount total()const;
    Amount residual()const;
    double step(double limit);
    GasVolume resampled(bool refine)const;
private:
    struct Rate {Amount in{};Loads body{};double signal{};bool bad{};};
    Setup setup_;
    I jump_;
    int size_;
    std::vector<std::uint8_t> solid_;
    std::vector<Gas> prim_;
    std::vector<Amount> state_,trial_,delta_;
    Amount initial_;
    Stats stats_;
    int index(I)const;
    Rate rhs(const std::vector<Amount>& q);
    bool stage(double dt,bool finish);
    template<int axis> void line(int start,Rate& out);
};
}
