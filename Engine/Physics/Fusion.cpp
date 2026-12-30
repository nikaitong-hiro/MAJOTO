#include "Process.hpp"

namespace ge::physics::exhibit {
Reaction fusion(std::uint64_t tick,std::uint32_t seed){
    // A single set of four hydrogen markers merges into one helium marker on a scheduled animation cue.
    constexpr unsigned cue=detail::period/2;
    Reaction out{};out.referenceMeV=26.73;
    for(unsigned i=0;i<slots;++i){
        const auto start=detail::offset(seed,i);
        auto& item=out.events[i];
        item=detail::event(tick,start,cue);
        out.completed+=detail::count(tick,start,cue);
        if(item.changed){out.products+=1;++out.released;}
        else{out.remaining+=4;++out.stored;}
    }
    return out;
}
}
