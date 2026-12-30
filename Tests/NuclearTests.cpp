#include "Physics/Nuclear.hpp"
#include "Test.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>

using ge::physics::Mode;
using namespace ge::physics::nuclear;

namespace {
constexpr double years_200=200.*365.*24.*3600.;

bool close(double actual,double expected,double tolerance=3.e-13){
    return std::abs(actual-expected)<=tolerance*std::max(1.,std::abs(expected));
}

void same_energy(Energy a,Energy b){
    CHECK(close(a.delayed,b.delayed) && close(a.heat,b.heat));
    CHECK(close(a.generated,b.generated) && close(a.rejected,b.rejected) && close(a.supplied,b.supplied));
}
}

TEST(nuclear,analytic_chain){
    const auto normal=evolve({},8.);
    CHECK(close(normal.parent,initial/2) && close(normal.daughter,initial/4) && close(normal.stable,initial/4));
    const double equal_daughter=initial*.5*std::numbers::ln2_v<double>;
    const auto equal=evolve({},8.,8.,8.);
    const auto near_equal=evolve({},8.,8.,std::nextafter(8.,9.));
    CHECK(close(equal.daughter,equal_daughter) && close(near_equal.daughter,equal_daughter));
    const auto fast_parent=evolve({},1.,std::numeric_limits<double>::denorm_min(),1.);
    const auto fast_daughter=evolve({},1.,1.,std::numeric_limits<double>::denorm_min());
    CHECK(fast_parent.parent==0 && close(fast_parent.daughter,initial/2) && close(fast_parent.stable,initial/2));
    CHECK(fast_daughter.daughter==0 && close(fast_daughter.parent,initial/2) && close(fast_daughter.stable,initial/2));
    const auto short_interval=evolve({},1.e-12);
    CHECK(short_interval.daughter>0 && short_interval.stable>0);
    const auto final=evolve({},years_200);
    CHECK(final.parent==0 && final.daughter==0 && final.stable==initial);
}

TEST(nuclear,stock_conservation){
    constexpr Inventory stock{3000.,700.,396.};
    CHECK(evolve(stock,0.)==stock);
    auto split=stock;
    for(int i=1;i<=1440;++i){
        split=evolve(split,1./120.);
        CHECK(split.parent>=0 && split.daughter>=0 && split.stable>=0);
        CHECK(close(split.parent+split.daughter+split.stable,initial));
    }
    const auto whole=evolve(stock,12.);
    CHECK(close(split.parent,whole.parent) && close(split.daughter,whole.daughter) && close(split.stable,whole.stable));
}

TEST(nuclear,afterheat_and_cooling){
    Settings live;
    Energy energy;
    advance(energy,live,8.,Mode::precision);
    CHECK(energy.delayed>40 && energy.heat>40 && energy.generated>0 && energy.supplied==800.);
    CHECK(std::abs(balance(energy))<1.e-10);
    Settings stopped=live;
    stopped.online=false;
    const auto before=measure({},energy,stopped,Mode::realtime);
    Energy cooled=energy;
    advance(cooled,stopped,2.,Mode::realtime);
    const auto after=measure({},cooled,stopped,Mode::realtime);
    CHECK(before.afterheat>10 && after.afterheat>5 && after.afterheat<before.afterheat);
    CHECK(after.power>2 && cooled.generated>energy.generated && cooled.supplied==energy.supplied);
    CHECK(std::abs(balance(cooled))<1.e-10);
    auto disconnected=live;
    disconnected.cooling=false;
    Energy isolated;
    advance(isolated,disconnected,8.,Mode::realtime);
    CHECK(isolated.supplied==144. && isolated.generated==0 && isolated.heat<energy.heat);
    CHECK(measure({},isolated,disconnected,Mode::precision).power==0);
    CHECK(std::abs(balance(isolated))<1.e-10);
}

TEST(nuclear,thermal_composition){
    Energy split,whole;
    for(Settings settings: {Settings{},Settings{true,true,false},Settings{false,false,true}}){
        const auto starting=whole;
        advance(whole,settings,8.,Mode::realtime);
        for(int i=0;i<960;++i) advance(split,settings,1./120.,Mode::precision);
        same_energy(whole,split);
        CHECK(std::abs(balance(whole))<1.e-10);
        CHECK(std::abs(balance(split))<1.e-9);
        CHECK(whole.supplied>=starting.supplied && whole.generated>=starting.generated && whole.rejected>=starting.rejected);
    }
    Energy long_run,long_split;
    advance(long_run,{},years_200,Mode::precision);
    advance(long_split,{},years_200*.4,Mode::realtime);
    advance(long_split,{},years_200*.6,Mode::realtime);
    same_energy(long_run,long_split);
    CHECK(close(long_run.delayed,16./.35) && close(long_run.heat,62.5));
    CHECK(std::abs(balance(long_run))<=1.e-14*long_run.supplied);
}

TEST(nuclear,detector_precision){
    Settings near;
    near.distance=2.;
    Settings far=near;
    far.distance=12.;
    const auto stock=evolve({},4.);
    const auto coarse=measure(stock,{},near,Mode::realtime);
    const auto fine=measure(stock,{},near,Mode::precision);
    const auto remote=measure(stock,{},far,Mode::realtime);
    near.shield=true;
    const auto shield=measure(stock,{},near,Mode::precision);
    CHECK(close(coarse.signal/remote.signal,36.) && coarse.activity==fine.activity);
    CHECK(shield.activity==fine.activity && close(shield.signal/fine.signal,.25));
    const double exact=fine.activity/(near.distance*near.distance-.4*.4);
    CHECK(std::abs(fine.signal-exact)<.001*std::abs(coarse.signal-exact));
    CHECK(measure({}, {}, {}, Mode::realtime).power==0);
}

TEST(nuclear,input_bounds){
    constexpr double inf=std::numeric_limits<double>::infinity();
    constexpr double nan=std::numeric_limits<double>::quiet_NaN();
    for(double value:{-1.,inf,nan}){
        test::throws<std::invalid_argument>([&]{evolve({},value);});
        test::throws<std::invalid_argument>([&]{evolve({},1.,value,1.);});
    }
    test::throws<std::invalid_argument>([]{evolve({},1.,1.,0.);});
    test::throws<std::invalid_argument>([]{evolve({-1.,0.,0.},1.);});
    Energy state;
    advance(state,{},1.,Mode::precision);
    const auto prior=state;
    for(double value:{1.99,12.01,inf,nan}){
        const Settings settings{false,true,true,value};
        test::throws<std::invalid_argument>([&]{advance(state,settings,1.,Mode::realtime);});
        test::throws<std::invalid_argument>([&]{measure({},state,settings,Mode::precision);});
    }
    test::throws<std::invalid_argument>([&]{advance(state,{},0.,static_cast<Mode>(10));});
    test::throws<std::invalid_argument>([&]{advance(state,{},std::numeric_limits<double>::max(),Mode::realtime);});
    test::throws<std::invalid_argument>([&]{advance(state,{},-1.,Mode::realtime);});
    advance(state,{},0.,Mode::realtime);
    CHECK(state==prior);
}
