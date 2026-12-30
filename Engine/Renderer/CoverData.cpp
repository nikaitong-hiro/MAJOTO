#include "CoverData.hpp"
#include <algorithm>
#include <bit>
#include <cstring>
#include <stdexcept>

namespace ge::render {
namespace {
constexpr std::size_t header=32,limit=1u<<20;
constexpr std::uint64_t magic=0x0001000356434a4dull; // MJCV, 3 channels, revision 1
static_assert(std::endian::native==std::endian::little&&sizeof(float)==4);
bool valid(const std::vector<float>& layer){
    return std::ranges::all_of(layer,[](float x){return x>=0.f&&x<=1.f;});
}
}
std::uint64_t asset_stamp(std::span<const std::byte> bytes,std::uint64_t seed) noexcept{
    // Word-wise checksum for cache invalidation, including the final partial word.
    auto h=(seed^0xcbf29ce484222325ull^bytes.size())*0x100000001b3ull;
    while(bytes.size()>=8){
        std::uint64_t w;std::memcpy(&w,bytes.data(),8);
        h=(h^w)*0x100000001b3ull;bytes=bytes.subspan(8);
    }
    for(auto c:bytes)h=(h^std::to_integer<unsigned>(c))*0x100000001b3ull;
    return h;
}
std::vector<std::byte> encode_cover(const CoverData& data,std::uint64_t key){
    const auto n=data[0].size();
    if(!n||n>limit)throw std::invalid_argument("invalid cover count");
    std::vector<std::byte> file(header+12*n);
    for(std::size_t i=0;i<3;++i){
        if(data[i].size()!=n||!valid(data[i]))throw std::invalid_argument("invalid cover channel");
        std::memcpy(file.data()+header+i*n*4,data[i].data(),n*4);
    }
    const std::uint64_t fields[]{magic,key,n,asset_stamp(std::span(file).subspan(header),key)};
    std::memcpy(file.data(),fields,sizeof fields);return file;
}
std::optional<CoverData> decode_cover(std::span<const std::byte> bytes,std::uint64_t key,std::size_t vertices){
    if(!vertices||vertices>limit||bytes.size()!=header+12*vertices)return {};
    std::uint64_t fields[4];std::memcpy(fields,bytes.data(),header);
    if(fields[0]!=magic||fields[1]!=key||fields[2]!=vertices||
       fields[3]!=asset_stamp(bytes.subspan(header),key))return {};
    CoverData data;
    for(std::size_t i=0;i<3;++i){
        data[i].resize(vertices);
        std::memcpy(data[i].data(),bytes.data()+header+i*vertices*4,4*vertices);
        if(!valid(data[i]))return {};
    }
    return data;
}
}
