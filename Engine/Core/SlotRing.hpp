#pragma once
#include <bit>
#include <cstdint>

namespace ge::core {
// Stateless cyclic selection for up to 32 slots. Bit zero names the first
// slot. A distance of zero means no match. The cursor denotes the last slot
// visited, so selecting it again takes one full revolution.
class SlotRing {
public:
    using Bits=std::uint32_t;
    constexpr explicit SlotRing(unsigned count):size_(count<=32?count:0){}
    constexpr unsigned size()const{return size_;}
    constexpr Bits mask()const{return size_?~Bits{}>>(32-size_):0;}
    constexpr bool accepts(Bits slots)const{return size_ && !(slots&~mask());}
    constexpr unsigned distance(unsigned cursor,Bits candidates)const{
        if(cursor>=size_||!candidates||!accepts(candidates))return 0;
        const Bits ahead=candidates&(~Bits{}<<cursor)&~(Bits{1}<<cursor);
        return unsigned(std::countr_zero(ahead?ahead:candidates))+(ahead?0:size_)-cursor;
    }
    // Preserve surviving indices when changing capacity. Reassign overflow
    // to the lowest free positions, saturating at the new capacity.
    constexpr Bits rebase(Bits occupied)const{
        Bits kept=occupied&mask();
        Bits free=mask()^kept;
        for(auto excess=occupied&~mask();excess&&free;excess&=excess-1){
            kept|=free&(~free+1);
            free&=free-1;
        }
        return kept;
    }
private:
    unsigned size_;
};
}
