#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <cstdint>

namespace ge {
// One controller per workload. A cost is measured in milliseconds per
// simulated target interval, independent of how rendering partitions time.
// The caller owns the clock and commits choices only at a safe boundary.
class AdaptiveQuality {
public:
    struct Limits {
        unsigned minimum=0,maximum=3;
        double budgetMs=11.7;
        unsigned intervalTicks=2,windowTicks=24,quietWindows=10;
        void validate()const{
            if(minimum>maximum||maximum>3||!(budgetMs>=.1&&budgetMs<=1000.)||
               !intervalTicks||intervalTicks>windowTicks||windowTicks>1000000||
               !quietWindows||quietWindows>10000)
                throw std::invalid_argument("invalid quality budget");
        }
    };
private:
    Limits limits_{};
    unsigned level_{},ticks_{},hot_{},quiet_{},warm_{};
    double total_{},mean_{};
    // Remember a transition which the device could not sustain. Retry it
    // when cheaper work at the current level predicts sufficient headroom.
    std::array<double,4> rejected_{},baseline_{};
    std::uint64_t changes_{},windows_{};
    void select(unsigned next){
        level_=next;
        hot_=quiet_=0;
        warm_=limits_.intervalTicks;
        ++changes_;
    }
public:
    const Limits& limits()const noexcept{return limits_;}
    unsigned level()const noexcept{return level_;}
    double costMs()const noexcept{return mean_;}
    std::uint64_t changes()const noexcept{return changes_;}
    std::uint64_t windows()const noexcept{return windows_;}
    void reset(Limits budget,unsigned initial){
        budget.validate();
        if(initial>3)throw std::invalid_argument("quality level");
        *this=AdaptiveQuality{};
        limits_=budget;
        level_=std::clamp(initial,budget.minimum,budget.maximum);
        warm_=budget.intervalTicks;
    }
    // Do not count presentation, pause or startup time as solver work.
    unsigned observe(double ms,unsigned ticks){
        if(!std::isfinite(ms)||ms<0.||ms>1.e9||!ticks||ticks>limits_.windowTicks)
            throw std::invalid_argument("quality sample");
        if(warm_){warm_-=std::min(warm_,ticks);return level_;}
        total_+=ms;ticks_+=ticks;
        if(ticks_<limits_.windowTicks)return level_;
        mean_=total_*limits_.intervalTicks/ticks_;
        ticks_=0;total_=0.;++windows_;
        const double target=limits_.budgetMs;
        if(level_<limits_.maximum){
            double& baseline=baseline_[level_+1];
            if(!baseline&&rejected_[level_+1])baseline=std::max(mean_,.001);
        }
        if(mean_>target*1.04){
            quiet_=0;
            if(level_>limits_.minimum&&(mean_>target*1.3||++hot_>=2)){
                rejected_[level_]=mean_;baseline_[level_]=0.;
                select(level_-1);
            }
        }else{
            hot_=0;
            if(level_==limits_.maximum||mean_>target*.77){quiet_=0;return level_;}
            const unsigned next=level_+1;
            if(rejected_[next]&&mean_*rejected_[next]>target*.93*baseline_[next]){
                quiet_=0;return level_;
            }
            if(++quiet_>=limits_.quietWindows){
                rejected_[next]=baseline_[next]=0.;
                select(next);
            }
        }
        return level_;
    }
};
}
