#include "Animation/MorphBank.hpp"
#include <array>
#include <limits>
#include <stdexcept>
using namespace ge::animation;
using ge::math::Vec3;
namespace {
void require(bool ok){if(!ok)throw std::runtime_error("morph test");}
void reject(auto f){
    try{f();}catch(const std::invalid_argument&){return;}
    throw std::runtime_error("expected invalid morph");
}
}
int main(){
    reject([]{MorphBank bank(0);});
    MorphBank bank(4);
    const MorphDelta first[]={{0,{1,2,0}},{3,{1,0,0}}},second[]={{2,{1,0,1}},{3,{0,4,0}}};
    bank.append(first);bank.append({});bank.append(second);
    constexpr double nan=std::numeric_limits<double>::quiet_NaN();
    for(auto item:{MorphDelta{0,{}},MorphDelta{1,{}},MorphDelta{4,{}},MorphDelta{2,{0,nan,0}}}){
        const MorphDelta bad[]={{1,{}},item};
        reject([&]{bank.append(bad);});
    }
    require(bank.channels()==3);
    std::array<Vec3,4> v{};v[3]={1,1,1};auto saved=v;
    for(auto w:{-1.01,1.02,nan}){
        reject([&]{bank.accumulate(std::array{1.,0.,w},v);});
        require(v==saved);
    }
    reject([&]{bank.accumulate(std::array{1.,0.},v);});
    reject([&]{bank.accumulate(std::array{1.,0.,1.},std::span(v).first(3));});
    bank.accumulate(std::array{0.,1.,0.},v);require(v==saved);
    bank.accumulate(std::array{.5,1.,-.25},v);
    require(v[0]==Vec3{.5,1.,0.}&&v[1]==Vec3{}&&v[2]==Vec3{-.25,0,-.25}&&v[3]==Vec3{1.5,0,1});
    bank.accumulate(std::array{-.5,0.,.25},v);require(v==saved);
}
