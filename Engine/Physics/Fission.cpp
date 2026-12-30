#include "Process.hpp"

namespace ge::physics::exhibit {
Reaction fission(std::uint64_t tick,std::uint32_t seed){
    // A single gold token splits into two blue tokens on a scheduled animation cue.
    constexpr unsigned cue=detail::period/2;
    Reaction out{};out.referenceMeV=200.;
    for(unsigned i=0;i<slots;++i){
        const auto start=detail::offset(seed,i);
        auto& item=out.events[i];
        item=detail::event(tick,start,cue);
        out.completed+=detail::count(tick,start,cue);
        if(item.changed){out.products+=2;++out.released;}
        else{out.remaining+=1;++out.stored;}
    }
    return out;
}
}
