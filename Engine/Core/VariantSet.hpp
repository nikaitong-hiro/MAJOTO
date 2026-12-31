#pragma once
#include <array>
#include <bit>
#include <cstdint>
#include <cstddef>
#include <optional>

namespace ge::core {
// Up to four groups of stable, two-bit option IDs. Each group has a bit
// mask, so disabling an option does not renumber the other choices.
// Use a single zero-th option (mask 1) for an unused or fixed group.
// The caller owns the schema/version. Never silently coerce untrusted bits.
template<std::size_t Groups>
class VariantSet {
    static_assert(Groups>=1 && Groups<=4);
    std::array<std::uint8_t,Groups> masks_;
public:
    using Code=std::uint8_t;
    constexpr explicit VariantSet(std::array<Code,Groups> masks):masks_(masks){}
    constexpr bool enabled(unsigned group,unsigned id)const{
        return group<Groups && id<4 && (masks_[group]&(1u<<id));
    }
    constexpr unsigned count(unsigned group)const{
        return group<Groups?std::popcount(masks_[group]&15u):0;
    }
    static constexpr unsigned index(unsigned group,unsigned code){
        return group<Groups?(code>>(group*2))&3u:4u;
    }
    constexpr bool valid(unsigned code)const{
        if(code>>(2*Groups))return false;
        for(unsigned g=0;g<Groups;++g)
            if(masks_[g]>15 || !enabled(g,index(g,code)))return false;
        return true;
    }
    constexpr std::optional<Code> with(unsigned group,unsigned code,unsigned id)const{
        if(!valid(code)||!enabled(group,id))return std::nullopt;
        const auto shift=2*group;
        return Code((code&~(3u<<shift))|(id<<shift));
    }
    constexpr std::optional<Code> next(unsigned group,unsigned code)const{
        if(group>=Groups||!valid(code))return std::nullopt;
        for(unsigned i=1;i<=4;++i){
            auto id=(index(group,code)+i)&3u;
            if(enabled(group,id))return with(group,code,id);
        }
        return std::nullopt;
    }
};
}
