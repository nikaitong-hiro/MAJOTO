#pragma once
#include <algorithm>
#include <cstdint>
#include <limits>
#include <stdexcept>

namespace ge::world {
// Integer 120 Hz clock. Step identity, not render-frame count, owns events.
// Keep wall time and scaled target exact to one millionth of a nanosecond.
// A policy chooses the rate. Advancing the target never pays for uncommitted work.
class StepClock {
public:
    using Count=std::uint64_t;
    static constexpr Count hz=120,second=1'000'000'000,normal=1'000'000,max_rate=100*normal;
    struct Snapshot {
        unsigned version=1;
        Count wall_ns{},target_ns{},fraction{},committed{},rate=normal;
        bool paused=false;
        bool operator==(const Snapshot&) const=default;
    };
    struct Batch {Count count{};bool failed{};};
private:
    Snapshot state_;
    static Count add(Count a,Count b){
        if(b>std::numeric_limits<Count>::max()-a)throw std::overflow_error("world clock overflow");
        return a+b;
    }
    static Count scaled(Count n,Count factor){
        if(factor && n>std::numeric_limits<Count>::max()/factor)throw std::overflow_error("world rate overflow");
        return n*factor;
    }
    static Count steps(const Snapshot& s){
        const Count rem=s.target_ns%second;
        return (s.target_ns/second)*hz+((rem*normal+s.fraction)*hz)/(second*normal);
    }
public:
    Snapshot snapshot() const{return state_;}
    bool restore(const Snapshot& s){
        if(s.version!=1||s.fraction>=normal||!s.rate||s.rate>max_rate||s.committed>steps(s))return false;
        state_=s;
        return true;
    }
    Count due() const{return steps(state_)-state_.committed;}
    Count phase() const{return ((state_.target_ns%second*normal+state_.fraction)*hz)%(second*normal);}
    void pause(bool value){state_.paused=value;}
    void rate(Count ppm){
        if(!ppm||ppm>max_rate)throw std::invalid_argument("invalid ppm");
        state_.rate=ppm;
    }
    void advance(Count elapsed_ns){
        auto next=state_;
        next.wall_ns=add(next.wall_ns,elapsed_ns);
        if(!next.paused){
            const Count small=(elapsed_ns%normal)*next.rate+next.fraction;
            const Count delta=add(scaled(elapsed_ns/normal,next.rate),small/normal);
            next.target_ns=add(next.target_ns,delta);
            next.fraction=small%normal;
        }
        state_=next;
    }
    // The owner stages the world update and events and returns true only after committing both.
    template<class Commit>Batch settle(Count cap,Commit&& commit){
        if(state_.paused)return {};
        const Count n=std::min(cap,due());
        for(Count i=0;i<n;++i){
            if(!commit(state_.committed+1))return {i,true};
            ++state_.committed;
        }
        return {n,false};
    }
};
}
