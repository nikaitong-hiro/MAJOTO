#include "Core/VariantSet.hpp"
#include <iostream>
using ge::core::VariantSet;
int main(){
    constexpr VariantSet<3> set({0b1011,0b0101,1});
    static_assert(set.valid(0)&&set.valid(11)&&!set.valid(2)&&!set.valid(4));
    static_assert(!set.valid(64)&&!set.valid(256)&&!set.with(3,0,1)&&!set.next(0,64));
    static_assert(set.next(0,9)==11&&set.next(0,11)==8&&set.with(1,11,0)==3);
    static_assert(!VariantSet<1>({0}).valid(0)&&!VariantSet<1>({17}).valid(0));
    static_assert(VariantSet<4>({15,15,15,15}).valid(255));
    unsigned total=0;
    for(unsigned a=1;a<=15;++a)for(unsigned b=1;b<=15;++b){
        VariantSet<2> options({std::uint8_t(a),std::uint8_t(b)});
        unsigned n=0;
        for(unsigned p=0;p<=255;++p){
            const bool expected=p<16&&(a&(1u<<(p%4)))&&(b&(1u<<(p/4)));
            if(options.valid(p)!=expected)return 1;
            if(!expected){
                if(options.next(0,p)||options.with(1,p,0))return 2;
                continue;
            }
            ++n;
            for(unsigned g=0;g<2;++g){
                unsigned q=p;
                for(unsigned i=0;i<options.count(g);++i){
                    auto r=options.next(g,q);
                    if(!r||!options.valid(*r)||options.index(1-g,*r)!=options.index(1-g,p))return 3;
                    q=*r;
                    if(q==p && i+1!=options.count(g))return 4;
                }
                if(p!=q)return 5;
            }
        }
        if(n!=options.count(0)*options.count(1))return 6;
        total+=n;
    }
    std::cout<<"225 schemas, 57600 codes, "<<total<<" valid selections, stable IDs and cycles PASS\n";
}
