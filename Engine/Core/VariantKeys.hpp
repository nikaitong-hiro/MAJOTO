#pragma once
#include "VariantSet.hpp"
#include <string_view>

namespace ge::core {
// Caller-owned, immutable keys. Empty entries are disabled. Keys only need
// to be unique within a group. Persist the selected keys, never their indices.
template<std::size_t Groups>
struct VariantKeys {
    using Code=typename VariantSet<Groups>::Code;
    using Keys=std::array<std::string_view,Groups>;
    std::array<std::array<std::string_view,4>,Groups> names{};

    constexpr bool valid()const{
        for(const auto& group:names){
            bool any=false;
            for(std::size_t i=0;i<4;++i){
                if(group[i].empty())continue;
                any=true;
                for(std::size_t j=0;j<i;++j)if(group[i]==group[j])return false;
            }
            if(!any)return false;
        }
        return true;
    }
    constexpr std::optional<Keys> unpack(unsigned code)const{
        if(!valid() || code>>(2*Groups))return std::nullopt;
        Keys keys{};
        for(unsigned g=0;g<Groups;++g){
            keys[g]=names[g][VariantSet<Groups>::index(g,code)];
            if(keys[g].empty())return std::nullopt;
        }
        return keys;
    }
    constexpr std::optional<Code> pack(const Keys& keys)const{
        if(!valid())return std::nullopt;
        unsigned result=0;
        for(unsigned g=0;g<Groups;++g){
            if(keys[g].empty())return std::nullopt;
            unsigned i=0;
            while(i<4 && names[g][i]!=keys[g])++i;
            if(i==4)return std::nullopt;
            result|=i<<(2*g);
        }
        return Code(result);
    }
    constexpr std::optional<Code> translate(unsigned code,const VariantKeys& destination)const{
        auto keys=unpack(code);
        return keys?destination.pack(*keys):std::nullopt;
    }
};
}
