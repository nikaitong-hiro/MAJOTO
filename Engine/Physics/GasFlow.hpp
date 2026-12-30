#pragma once
#include <cstdint>
#include <span>
#include <vector>

namespace ge::physics {
// Conservative 2D Euler gas, SI, per metre of span. Positive x right, y up.
// The stationary wall impulse is integrated from the actual face flux.
class GasFlow {
public:
    struct Gas { double rho{},u{},v{},p{}; };
    struct Amount {
        double mass{},x{},y{},energy{};
        Amount operator+(Amount b)const{return {mass+b.mass,x+b.x,y+b.y,energy+b.energy};}
        Amount operator-(Amount b)const{return {mass-b.mass,x-b.x,y-b.y,energy-b.energy};}
        Amount operator*(double k)const{return {mass*k,x*k,y*k,energy*k};}
    };
    enum class Edge { sealed, duct, exterior }; // duct has slip sides
    struct Stats {
        double time{},dt{},courant{},forceX{},forceY{};
        std::uint64_t steps{},retries{};
        Amount boundaryIn{},bodyImpulse{};
    };
    static constexpr double gamma=1.4;
    static constexpr double R=287.05287;
    GasFlow(int nx,int ny,double spacing,Edge edges,Gas ambient,
            std::span<const Gas> field={},std::span<const std::uint8_t> solids={});
    int width()const{return nx_;}
    int height()const{return ny_;}
    double dx()const{return dx_;}
    const Stats& stats()const{return stats_;}
    Gas inlet()const{return ambient_;}
    bool solid(int i,int j)const;
    Gas gas(int i,int j)const;
    static double sound(Gas q);
    static double mach(Gas q);
    static double temperature(Gas q);
    Amount total()const;
    Amount residual()const{return total()-initial_-stats_.boundaryIn+stats_.bodyImpulse;}
    double step(double limitSeconds); // one CFL-limited step, no mutation on failure
    GasFlow resampled(bool refine)const; // 2:1 conservative transfer, aligned walls
private:
    int nx_,ny_;
    double dx_;
    Edge edge_;
    Gas ambient_;
    std::vector<std::uint8_t> solid_;
    std::vector<Amount> state_,trial_,delta_;
    std::vector<Gas> prim_;
    Amount initial_;
    Stats stats_;
    int index(int i,int j)const;
    struct Rate { Amount in{},body{}; double speed{}; };
    Rate rhs(const std::vector<Amount>& values);
};
}
