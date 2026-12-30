#include "Platform/Platform.hpp"
#include <Windows.h>
#include <mmsystem.h>
#include <algorithm>
#include <cmath>
#include <numbers>

namespace ge::platform {
// One short mechanical warning horn. No external assets, no changes to system audio settings.
std::vector<std::byte> alarm_wave(){
    constexpr unsigned rate=24000,count=13200;
    std::vector<std::byte> pcm;
    pcm.reserve(44+2*count);
    auto put=[&](unsigned value,int bytes){for(int k=0;k<bytes;++k) pcm.push_back(std::byte(value>>(k*8)));};
    auto tag=[&](const char* p){for(int i=0;i<4;++i) pcm.push_back(std::byte(p[i]));};
    tag("RIFF");put(36+count*2,4);tag("WAVE");tag("fmt ");put(16,4);
    put(1,2);put(1,2);put(rate,4);put(rate*2,4);put(2,2);put(16,2);tag("data");put(count*2,4);
    double phase=0;
    for(unsigned i=0;i<count;++i){
        double t=double(i)/rate,env=std::min({1.,t/.023,(.55-t)/.11});
        phase+=2*std::numbers::pi*(285.-12*t+3*std::sin(37*t))/rate;
        double value=env*4200*(std::sin(phase)+.32*std::sin(phase*2)+.16*std::sin(phase*3));
        put(unsigned(int(value)),2);
    }
    return pcm;
}
void signal_alarm(){
    static const auto tone=alarm_wave();
    PlaySoundW(reinterpret_cast<LPCWSTR>(tone.data()),nullptr,SND_MEMORY|SND_ASYNC|SND_NODEFAULT);
}
}
