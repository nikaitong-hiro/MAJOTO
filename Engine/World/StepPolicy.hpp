#pragma once
#include "StepClock.hpp"
#include <array>
#include <optional>
#include <string_view>

namespace ge::world {
using Tick=StepClock::Count;
enum class Mode { realTime,reference };
struct RunMode {
    Mode value=Mode::realTime;
    bool select(Mode next,const StepClock& clock){
        if(value!=next&&!clock.snapshot().paused)return false;
        value=next;return true;
    }
};
struct Cursor {
    unsigned version=1;
    Tick committed{},event{};
    bool accept(Tick next,bool changed){
        if(!next||committed+1!=next)return false;
        committed=next;if(changed)event=next;
        return true;
    }
    bool valid(Tick through)const{return version==1&&committed==through&&event<=through;}
    bool operator==(const Cursor&)const=default;
};

// One governor per world, shared by all cooperating systems. A lower target rate
// affects future elapsed time only. A render bottleneck alone cannot slow physics.
struct Budget {
    unsigned batch=9,busyFrames=6,spareFrames=30;
    unsigned minimum=400000,down=100000,up=50000;
    void validate()const{
        if(!batch||!busyFrames||!spareFrames||minimum==0||minimum>StepClock::normal||
           !down||!up||down>StepClock::normal||up>StepClock::normal)
            throw std::invalid_argument("invalid catch-up budget (steps, frames, ppm)");
    }
};
struct Governor {
    unsigned ppm=StepClock::normal,busy{},spare{};
    bool valid(const Budget& p)const{
        return ppm>=p.minimum&&ppm<=StepClock::normal&&busy<p.busyFrames&&spare<p.spareFrames&&!(busy&&spare);
    }
    void observe(const Budget& p,Tick before,Tick debt,Tick used,Tick cap){
        p.validate();
        if(!valid(p))throw std::invalid_argument("invalid governor");
        if(debt&&debt>=before&&used==cap){
            spare=0;
            if(++busy==p.busyFrames){
                ppm=std::max(p.minimum,ppm>p.down?ppm-p.down:0u);busy=0;
            }
        }else if(!debt&&used<cap){
            busy=0;
            if(++spare==p.spareFrames){
                ppm=std::min(unsigned(StepClock::normal),ppm+p.up);spare=0;
            }
        }else busy=spare=0;
    }
};
enum class Precision { off,approximate,live,reference };
enum class Work { simulation,display };
struct Limits {
    Precision floor=Precision::off,ceiling=Precision::reference;
    std::optional<Precision> lock{};
};
struct Quality {
    // Nearest project / scene / region / object / device override wins.
    std::array<std::optional<Limits>,5> layers{};
    unsigned supported=15;
    Work kind=Work::simulation;
    unsigned lowerAfter=4,raiseAfter=18;
};
struct Signal {
    Precision required=Precision::off,node=Precision::off;
    bool cpu{},gpu{},distant{},interacting{},important{};
};
struct Allocation {
    Precision level=Precision::live;
    unsigned pending{};
    Precision candidate=Precision::live;
    int origin=-1;
    std::string_view reason="initial";
    // Invalid or rejected migrations leave the last committed allocation untouched.
    template<class Transfer>std::string_view update(const Quality& q,const Signal& s,Transfer&& transfer){
        Limits range;int source=-1;
        for(int i=4;i>=0;--i)if(q.layers[i]){source=i;range=*q.layers[i];break;}
        auto low=std::max({range.floor,s.required,s.node}),high=range.ceiling;
        if(low>high)return "dependency/node exceeds ceiling";
        if(range.lock){
            if(*range.lock<low||*range.lock>high)return "lock violates minimum or maximum";
            low=high=*range.lock;
        }
        auto valid=[&](Precision p){return p>=low&&p<=high&&(q.supported&(1u<<unsigned(p)));};
        bool pressure=q.kind==Work::simulation?s.cpu:s.gpu;
        bool cheap=!s.interacting&&!s.important&&(s.distant||pressure);
        int wish=cheap?1:2,rank=10;
        auto next=level;
        for(int i=0;i<4;++i)if(valid(Precision(i))){
            const int diff=std::max(i-wish,wish-i);
            if(diff<=rank){next=Precision(i);rank=diff;}
        }
        if(rank==10)return "unsupported precision";
        std::string_view why=range.lock?"locked":s.node>range.floor&&next==s.node?"node":
            s.required>range.floor&&next==s.required?"dependency":s.interacting?"interaction":
            s.important?"important":s.distant?"distance":pressure?(q.kind==Work::simulation?"CPU":"GPU"):"headroom";
        if(next!=level){
            const unsigned wait=next<level?q.lowerAfter:q.raiseAfter;
            const unsigned n=candidate==next?pending+1:1;
            if(valid(level)&&!s.interacting&&!s.important&&n<wait){candidate=next;pending=n;return {};}
            if(!transfer(level,next))return "state transfer rejected";
        }
        level=candidate=next;origin=source;pending=0;reason=why;return {};
    }
};
}
