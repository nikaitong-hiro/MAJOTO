#pragma once
#include "Logic/Flow.hpp"
#include <cstdint>
#include <stdexcept>
namespace ge::world {
// A world clock is an absolute cursor, independent of the local solver clock.
// Blocked time is consumed. A later policy change cannot replay that interval.
enum class TimeSource { present,remote,offline };
struct Interval {
    std::uint64_t cursor{},elapsed{};
};
inline Interval time_window(std::uint64_t from,std::uint64_t to,logic::Policy policy,TimeSource source){
    if(to<=from) return {from,0};
    bool allowed=source==TimeSource::present || (!policy.require_player &&
        (source==TimeSource::offline?policy.offline:policy.remote));
    return {to,allowed?to-from:0};
}
}
