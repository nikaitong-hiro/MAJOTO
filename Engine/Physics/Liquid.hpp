#pragma once
#include "Substance.hpp"
#include <array>
#include <cstdint>
#include <string>

namespace ge::physics::service {
enum class Command { run,power,valve,sensor,heater,pause,precision };
enum class State { idle,priming,filling,noPower,shut,missing,settling,finished };
struct Meter {
    std::uint64_t ticks{},lastEdge{},lastFault{},lastRecovery{};
    unsigned outages{},faults{},starts{},completions{};
    double valve{},litresSec{},volts{},amps{},inputJ{},cableJ{},pumpJ{},heaterJ{},bathJ{},fraction{};
    std::uint64_t carry{}; // 1 / 3,000,000,000 of a control tick
    bool requested{},energized=true,admit=true,probe=true,heating{},paused{},fine{};
    int settle{};
};
class Station {
    using Water=matter::Water;
    static constexpr std::int64_t cellMg=500000;
    Water supply=Water::at(18000000,295.15);
    Water receiving=Water::at(4000000,281.15);
    std::array<Water,4> line{};
    Water sealed=Water::at(250000,268.15);
    Meter m;
    bool cabin_{};
    void tick(double airK,double receiverK);
    void integrate(double seconds,double airK,double receiverK);
    void transfer(std::int64_t mg,double work);
    void validate()const;
    void halt();
public:
    static constexpr int hz=120;
    static constexpr std::int64_t doseMg=10000000;
    static constexpr std::int64_t lineMg=cellMg*4;
    static constexpr std::int64_t cabinMg=200000000;
    static Station cabin();
    bool potable()const{return cabin_;}
    void disconnect();
    auto goalMg()const{return cabin_?cabinMg+lineMg:doseMg;}
    const auto& meter()const{return m;}
    const auto& source()const{return supply;}
    const auto& receiver()const{return receiving;}
    const auto& pipe()const{return line;}
    const auto& sample()const{return sealed;}
    auto withdrawn()const{return (cabin_?cabinMg+lineMg:18000000LL)-supply.mg;}
    auto delivered()const{return receiving.mg-(cabin_?0LL:4000000LL);}
    std::int64_t retained()const;
    double heatError()const;
    double electricalError()const;
    bool complete()const{return withdrawn()==goalMg();}
    State status()const;
    void command(Command);
    void advance(double seconds,double airK=288.15,double receiverK=0.);
    std::string save()const;
    static Station load(const std::string&);
};
}
