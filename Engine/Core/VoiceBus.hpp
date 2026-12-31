#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>

namespace ge::audio {
// Real-time, mono PCM to stereo speech bus. Clip storage belongs to the
// caller and must remain stable until the line ends or clear() returns.
// One audio-thread owner. No file access, allocations or locks in render().
class VoiceBus {
public:
    using Pcm=std::int16_t;
    static constexpr unsigned rate=48000;
    struct Line {
        std::span<const Pcm> samples{};
        unsigned hz{},priority{};
        float gain=1.f,pan=0.f;
    };
    struct Frame {float left{},right{},bed=1.f;};
    bool play(Line next) noexcept {
        if(next.samples.empty()||!next.hz||next.hz>192000||
           !std::isfinite(next.gain)||next.gain<=0.f||next.gain>2.f||
           !std::isfinite(next.pan)||std::abs(next.pan)>1.f||
           (busy()&&next.priority<line_.priority))return false;
        // Preserve the last output across preemption, with a 4 ms release.
        tailL_=lastL_;tailR_=lastR_;release_=fadeFrames;
        line_=next;index_=phase_=0;
        left_=next.gain*std::sqrt(1.f-std::max(0.f,next.pan));
        right_=next.gain*std::sqrt(1.f+std::min(0.f,next.pan));
        return true;
    }
    void clear() noexcept {*this=VoiceBus{};}
    bool busy()const noexcept{return index_<line_.samples.size();}
    Frame tick() noexcept {
        // Follow the presence of a line, so pauses inside a word do not pump.
        duck_+=((busy()?1.f:0.f)-duck_)*(busy()?.005f:.00025f);
        if(duck_<1.e-6f)duck_=0.f;
        float l=0,r=0;
        if(busy()){
            playing_=true;
            auto samples=line_.samples;
            float a=samples[index_],b=samples[std::min(index_+1,samples.size()-1)];
            const float value=a+(b-a)*(float(phase_)/rate);
            l=value*left_;r=value*right_;
            phase_+=line_.hz;
            index_+=phase_/rate;phase_%=rate;
        }else if(playing_){
            playing_=false;
            tailL_=lastL_;tailR_=lastR_;release_=fadeFrames;
        }
        if(release_){
            const float t=float(--release_)/fadeFrames;
            l+=t*(tailL_-l);r+=t*(tailR_-r);
        }
        lastL_=l;lastR_=r;
        return {l,r,1.f-.38f*duck_};
    }
    // 'bed' contains effects already scaled for the listener. The caller
    // applies any separate bus volume before requesting attenuation.
    void render(std::span<Pcm> bed) noexcept {
        for(std::size_t j=0;j+1<bed.size();j+=2){
            const auto v=tick();
            bed[j]=clip(bed[j]*v.bed+v.left);
            bed[j+1]=clip(bed[j+1]*v.bed+v.right);
        }
    }
    static Pcm clip(float x)noexcept{
        return static_cast<Pcm>(std::lround(std::clamp(x,-32768.f,32767.f)));
    }
private:
    static constexpr unsigned fadeFrames=rate/250;
    Line line_{};
    bool playing_{};
    std::size_t index_{};
    unsigned phase_{},release_{};
    float left_{},right_{},duck_{},lastL_{},lastR_{},tailL_{},tailR_{};
};
}
