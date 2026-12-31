#include "Core/VariantKeys.hpp"
#include <algorithm>
#include <iostream>
using ge::core::VariantKeys;
constexpr auto catalog(){
    VariantKeys<2> cat;
    cat.names[0]={"A","","C","D"};
    cat.names[1]={"","B","C",""};
    return cat;
}
static_assert(catalog().pack({"C","B"})==6);
static_assert(!catalog().unpack(0) && !catalog().unpack(260));
static_assert(!catalog().pack({"","C"}) && !catalog().pack({"B","A"}));
static_assert(!VariantKeys<1>{}.valid());
int main(){
    auto bad=catalog();
    bad.names[0][1]="A";
    if(bad.valid()||bad.unpack(4)||bad.pack({"A","B"}))return 1;
    auto newer=catalog();
    newer.names[1][1]="other";
    if(catalog().translate(4,newer)||catalog().translate(0,newer)||catalog().translate(8,newer)!=8)return 2;
    unsigned trials=0;
    VariantKeys<4> full;
    for(auto& g:full.names)g={"a","b","c","d"};
    auto moved=full;
    for(unsigned group=0;group<4;++group){
        auto& row=moved.names[group];
        do{
            for(unsigned v=0;v<=255;++v){
                auto updated=full.translate(v,moved);
                if(!updated||moved.translate(*updated,full)!=v||moved.unpack(*updated)!=full.unpack(v))return 3;
                ++trials;
            }
        }while(std::next_permutation(row.begin(),row.end()));
    }
    std::cout<<"PASS "<<trials<<" remaps, sparse keys, duplicates, missing choices and invalid codes\n";
}
