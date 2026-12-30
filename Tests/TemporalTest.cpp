#include "Renderer/Temporal.hpp"
#include <array>
#include <stdexcept>
using namespace ge::render;
int main(){
    using Pixels=std::array<std::uint8_t,8>;
    const Pixels dark{}, pulse{24,24,24,255,255,255,255,0}, back{12,0,0,0,0,0,13,0};
    auto a=temporal_change({},dark,pulse);
    if(a.peak!=765||a.absoluteRgb!=837||a.jumps!=2||a.reversals)return 1;
    auto b=temporal_change(dark,pulse,dark);
    if(b.reversals!=2||b.jumps!=2)return 2;
    if(temporal_change(dark,pulse,back,60,12).reversals!=1)return 3;
    if(temporal_change(pulse,dark,dark).reversals)return 4;
    if(temporal_change({},dark,Pixels{0,0,0,255}).absoluteRgb)return 5;
    for(int test=0;test<5;++test){
        try{
            auto p=std::span<const std::uint8_t>(pulse);
            (void)temporal_change(test==0?p.first(4):p,test==1?p.first(7):p,
                test==2?p.first(4):p,test==3?766u:test==4?12u:72u);
            return 6;
        }catch(const std::invalid_argument&){}
    }
    return 0;
}
