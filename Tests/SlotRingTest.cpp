#include "Core/SlotRing.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <random>
using ge::core::SlotRing;
static_assert(SlotRing{0}.mask()==0&&SlotRing{33}.size()==0);
static_assert(SlotRing{32}.distance(31,0x80000000u)==32);
static_assert(SlotRing{32}.distance(31,1u)==1);
static_assert(!SlotRing{3}.distance(0,9u)&&!SlotRing{5}.distance(5,4u));
static_assert(SlotRing{3}.rebase(0b10100)==0b101);
static void check(bool ok){if(!ok)std::abort();}
int main(){
    std::mt19937 random(7473);
    unsigned long long cases=0;
    for(unsigned n=1;n<=32;++n){
        const SlotRing ring(n);
        const unsigned count=n<=12?(1u<<n):4096;
        for(unsigned k=0;k<count;++k){
            const std::uint32_t raw=n<=12?k:random();
            const auto set=raw&ring.mask();
            check(ring.accepts(set));
            for(unsigned c=0;c<n;++c){
                unsigned expected=0;
                for(unsigned j=1;j<=n;++j)if(set&(1u<<((c+j)%n))){expected=j;break;}
                check(ring.distance(c,set)==expected);++cases;
            }
            auto input=std::uint32_t(random());
            auto output=ring.rebase(input);
            check(ring.accepts(output)&&(output&input)==(input&ring.mask()));
            check(std::popcount(output)==std::min(int(n),std::popcount(input)));
            check(ring.rebase(output)==output);
        }
    }
    std::printf("PASS %llu cyclic lookups and 32 capacity transitions\n",cases);
}
