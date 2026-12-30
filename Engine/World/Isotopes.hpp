#pragma once
#include "Physics/Nuclear.hpp"
#include "Physics/Process.hpp"
#include "Logic/Flow.hpp"
#include <filesystem>
namespace ge::world {
namespace nuc=physics::nuclear;
enum class Bench : unsigned { detector, generator, micro, fission, fusion, transport };
struct IsotopeState {
    std::uint64_t tick{},clock{};
    physics::Mode mode=physics::Mode::realtime;
    nuc::Settings settings{};
    nuc::Inventory material{};
    nuc::Energy energy{},epoch_energy{};
    std::uint64_t epoch_tick{};
    logic::Policy policy{true,true,true,false};
    unsigned events{};
    std::uint32_t seed=6367;
    bool operator==(const IsotopeState&) const=default;
};
struct Sample {
    double first{},second{};
    unsigned phase{};
};
struct Counts {unsigned parent{},daughter{},stable{};};
class IsotopeLab {
    IsotopeState s_;
    bool paused_=true;
    unsigned alerts_{};
    void advance_to(std::uint64_t,bool remote,bool offline);
public:
    static constexpr unsigned hz=120, size=512;
    static constexpr std::uint64_t limit=std::uint64_t(hz)*86400*365*200;
    explicit IsotopeLab(physics::Mode mode=physics::Mode::realtime,std::uint32_t seed=6367);
    const IsotopeState& state() const{return s_;}
    nuc::Output output() const{return nuc::measure(s_.material,s_.energy,s_.settings,s_.mode);}
    physics::exhibit::Reaction reaction(Bench bench) const{
        if(bench==Bench::fission)return physics::exhibit::fission(s_.tick,s_.seed);
        if(bench==Bench::fusion)return physics::exhibit::fusion(s_.tick,s_.seed);
        throw std::invalid_argument("Not a reaction exhibit");
    }
    physics::exhibit::Stream markers() const{
        return physics::exhibit::transport(s_.tick,s_.seed,s_.settings.shield,unsigned(s_.settings.distance-2.));
    }
    double seconds() const{return double(s_.tick)/hz;}
    unsigned alerts() const{return alerts_;}
    bool paused() const{return paused_;}
    void pause(bool);
    void advance(std::uint64_t ticks=1);
    void catch_up(std::uint64_t absolute_clock,bool offline);
    bool change(physics::Mode);
    bool setup(nuc::Settings);
    bool rules(logic::Policy);
    Sample sample(unsigned index) const;
    Counts counts() const;
    double field(double x,double z) const;
    std::string save() const;
    void restore(std::string_view);
    void save_file(const std::filesystem::path&) const;
    void load_file(const std::filesystem::path&);
};
}
