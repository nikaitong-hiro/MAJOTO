#include "Core/VoiceBus.hpp"
#include <array>
#include <cstdio>
#include <limits>
#include <vector>
using Bus=ge::audio::VoiceBus;
#define CHECK(x) do { if(!(x)){std::printf("failed at %d\n",__LINE__);return 1;} }while(false)
int main(){
    Bus a,b;
    std::array<Bus::Pcm,3200> tone{};
    for(int i=0;i<3200;++i)tone[i]=static_cast<Bus::Pcm>((i%256-128)*100);
    CHECK(!a.play({{},32000,1})&&!a.play({tone,0,1})&&!a.play({tone,200000,1}));
    CHECK(!a.play({tone,32000,1,1.f,2.f})&&!a.play({tone,32000,1,0.f}));
    CHECK(!a.play({tone,32000,1,std::numeric_limits<float>::quiet_NaN()}));
    CHECK(a.play({tone,32000,2})&&b.play({tone,32000,2}));
    CHECK(!a.play({tone,32000,1}));
    std::vector<Bus::Pcm> whole(9600,1000),parts=whole;
    a.render(whole);
    for(unsigned i=0;i<parts.size();i+=74)b.render(std::span(parts).subspan(i,std::min<std::size_t>(74,parts.size()-i)));
    CHECK(!a.busy()&&!b.busy()&&whole==parts&&whole[600]==whole[601]);
    CHECK(a.play({tone,32000,1,1.f,-1.f}));
    Bus::Frame f{};
    for(int i=0;i<=301;++i)f=a.tick();
    CHECK(std::abs(f.left-7266.6667)<.01&&f.right==0&&f.bed<.7f);
    CHECK(a.play({tone,48000,2,1.f,1.f}));
    auto first=a.tick();
    CHECK(std::abs(first.left-f.left)<60&&std::abs(first.right)<90);
    for(int i=0;i<200;++i)f=a.tick();
    CHECK(f.left==0&&f.right==tone[200]);
    for(int i=0;i<80000;++i)f=a.tick();
    CHECK(f.left==0&&f.right==0&&f.bed==1&&!a.busy());
    CHECK(a.play({tone,44100,1}));
    int total=0;while(a.busy()&&total<4000){++total;a.tick();}
    CHECK(total==(3200*48000+44099)/44100);
    a.clear();f=a.tick();CHECK(f.left==0&&f.right==0&&f.bed==1);
    std::array<Bus::Pcm,80> shortLine{};
    shortLine.fill(30000);
    CHECK(a.play({shortLine,48000,1}));
    for(int i=0;i<80;++i)f=a.tick();
    CHECK(f.left>10000&&std::abs(f.left-a.tick().left)<100);
    CHECK(Bus::clip(50000)==32767&&Bus::clip(-50000)==-32768);
    std::puts("PASS mono resampling, chunk invariance, channel balance, interruption, release, ducking and clear");
}
