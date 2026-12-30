#include "Renderer/Visibility.hpp"
#include "Renderer/CoverData.hpp"
#include "Test.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
namespace {
using namespace ge::render;
using namespace ge::math;
std::vector<CoverVertex> sheet(){
    return {{{-.06,-.06,-.04},0,0},{{.06,-.06,-.04},1,0},{{.06,.06,-.04},1,1},{{-.06,.06,-.04},0,1},
            {{0,0,0}},{{-.03,0,0}},{{.03,0,0}},{{.06,0,0}},{{.12,0,0}},{{0,0,-.08}},{{0,0,.3}}};
}
constexpr std::array<std::uint32_t,6> indices{0,1,2,0,2,3};
TEST(visibility,depth_bias_edge_and_range){
    auto v=sheet();
    auto c=local_cover(v,indices,{});
    CHECK(c.size()==v.size()&&c[4]>.999f&&c[7]>.18f&&c[7]<.82f);
    CHECK(c[0]==0&&c[8]==0&&c[9]==0&&c[10]==0);
    v[4].position.z=-.038;
    CHECK(local_cover(v,indices,{})[4]==0);
    CHECK(local_cover(v,{}, {})[5]==0);
}
TEST(visibility,cutout_and_winding){
    auto v=sheet();
    std::array<std::uint8_t,8> alpha{0,0,0,0,255,255,255,255};
    auto c=local_cover(v,indices,{},{alpha,2,1});
    CHECK(c[5]==0&&c[6]>.999f);
    auto reverse=indices;std::ranges::reverse(reverse);
    for(auto& p:v)p.u-=1.;
    CHECK(local_cover(v,reverse,{},{alpha,2,1})==c);
}
TEST(visibility,orientation_and_translation){
    auto v=sheet();
    CoverLight l;
    l.direction={1,0,-1};
    auto c=local_cover(v,indices,l);
    CHECK(c[5]>.98&&c[6]<.02);
    l.centre={312,57,-82};
    for(auto& p:v)p.position=p.position+l.centre;
    auto shifted=local_cover(v,indices,l);
    for(std::size_t i=0;i<c.size();++i)CHECK(std::abs(c[i]-shifted[i])<1.e-4);
    l.direction={0,1,0};
    CHECK(local_cover(v,indices,l)[4]==0);
}
TEST(visibility,reject_invalid_inputs){
    auto v=sheet();
    auto bad=indices;bad[0]=888;
    test::throws<std::invalid_argument>([&]{local_cover(v,bad,{});});
    test::throws<std::invalid_argument>([&]{local_cover(v,indices,{{},{}});});
    test::throws<std::invalid_argument>([&]{local_cover(v,indices,{},{ {},2,2});});
    v[0].u=std::numeric_limits<double>::quiet_NaN();
    test::throws<std::invalid_argument>([&]{local_cover(v,indices,{});});
}
TEST(visibility,portable_cache_roundtrip){
    CoverData data;
    for(int i=0;i<3;++i)data[i]=local_cover(sheet(),indices,{{},{double(i-1),0,-1}});
    const auto bytes=encode_cover(data,7421);
    CHECK(decode_cover(bytes,7421,11)==data);
    CHECK(!decode_cover(bytes,7422,11)&&!decode_cover(bytes,7421,10));
    for(std::size_t n=0;n<bytes.size();++n){
        CHECK(!decode_cover(std::span(bytes).first(n),7421,11));
        auto corrupt=bytes;corrupt[n]^=std::byte{0x80};CHECK(!decode_cover(corrupt,7421,11));
    }
    CHECK(!decode_cover(bytes,7421,std::numeric_limits<std::size_t>::max()));
    data[1][0]=std::numeric_limits<float>::infinity();
    test::throws<std::invalid_argument>([&]{encode_cover(data,7421);});
}
}
