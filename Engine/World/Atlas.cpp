#include "World/Atlas.hpp"
#include "Platform/Platform.hpp"
#include <algorithm>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <limits>
#include <utility>

namespace ge::world::space {
namespace {
static_assert(std::endian::native==std::endian::little);
void ensure(bool ok){if(!ok) throw std::invalid_argument("corrupt geographic dataset");}
template<class T>T parse(std::string_view text){
    T t{};auto stop=text.data()+text.size();auto result=std::from_chars(text.data(),stop,t);
    ensure(result.ec==std::errc{} && result.ptr==stop);return t;
}
std::string_view field(std::string_view& row,char delimiter){
    auto i=row.find(delimiter);
    ensure(i!=row.npos);
    const auto value=row.substr(0,i);row.remove_prefix(i+1);
    return value;
}
struct Input {
    std::span<const std::byte> buffer;
    template<class T>T get(){
        T v{};ensure(buffer.size()>=sizeof(v));std::memcpy(&v,buffer.data(),sizeof(v));
        buffer=buffer.subspan(sizeof(v));return v;
    }
};
}
Ground EarthAtlas::sample(double lat,double lon) const{
    if(!std::isfinite(lat) || std::abs(lat)>90 || !std::isfinite(lon))throw std::invalid_argument("invalid latitude or longitude");
    const double x=std::remainder(lon,360.)*12+cols,y=(90-lat)*12;
    int a=int(x)%cols,b=(a+1)%cols,n=int(y);
    const double t=x-int(x);
    auto z=[&](int row){return row>=rows?2810.:std::lerp(double(heights_[row*cols+a]),double(heights_[row*cols+b]),t);};
    const auto i=std::min(rows-1,int(y+.5))*cols+(t<.5?a:b);
    return {std::lerp(z(n),z(n+1),y-n),land(i)};
}
EarthAtlas::EarthAtlas(const std::filesystem::path& dir){
    auto relief=platform::read_file(dir/"Planet/Elevation.bin",cols*rows*2);
    mask_=platform::read_file(dir/"Planet/Land.bits",cols*rows/8);
    ensure(relief.size()==cols*rows*2 && mask_.size()==cols*rows/8);
    heights_.resize(cols*rows);std::memcpy(heights_.data(),relief.data(),relief.size());
    ensure(heights_[0]==-4290 && heights_.back()==2774);
    auto raw=platform::read_file(dir/"Earth/Cities.tsv",2000000);
    ensure(!raw.empty());
    std::string_view lines{reinterpret_cast<const char*>(raw.data()),raw.size()};
    while(!lines.empty()){
        auto row=lines.find('\n')==lines.npos?std::exchange(lines,{}):field(lines,'\n');
        if(row.ends_with('\r'))row.remove_suffix(1);
        City city;
        auto lon=parse<double>(field(row,'\t')),lat=parse<double>(field(row,'\t'));
        ensure(std::abs(lon)<=180 && std::abs(lat)<=90);
        city.population=parse<unsigned>(field(row,'\t'));
        city.name=field(row,'\t');city.zh=row;
        ensure(!city.name.empty() && !city.zh.empty() && city.zh.find('\t')==std::string::npos);
        const auto ground=sample(lat,lon);
        city.location={lat,lon,ground.land?ground.meters:0.};
        cities_.push_back(std::move(city));
    }
    ensure(!cities_.empty());
    auto bytes=platform::read_file(dir/"Earth/Roads.bin",32000000);
    Input in{bytes};ensure(in.get<unsigned>()==0x31524a4d);
    const unsigned count=in.get<unsigned>();ensure(count && count<=500000);
    roads_.reserve(count);vertices_.reserve(bytes.size()/8);
    for(unsigned i=0;i<count;++i){
        auto first=vertices_.size();const unsigned size=in.get<unsigned>();
        ensure(size>=2 && size<=in.buffer.size()/8);
        math::Vec3 center{};
        for(unsigned k=0;k<size;++k){
            const double lon=in.get<float>(),lat=in.get<float>();
            ensure(std::abs(lon)<=180 && std::abs(lat)<=90);
            const auto terrain=sample(lat,lon);
            const auto v=to_ecef({lat,lon,terrain.land?terrain.meters:0.});
            center=center+v;vertices_.push_back(v);
        }
        center=center*(1./size);
        double radius=0.;
        for(auto k=first;k<vertices_.size();++k)radius=std::max(radius,math::length(vertices_[k]-center));
        roads_.push_back({first,size,center,radius});
    }
    ensure(in.buffer.empty());
}
std::size_t EarthAtlas::city_index(std::string_view name) const{
    for(std::size_t i=0;i<cities_.size();++i)
        if(cities_[i].name==name || cities_[i].zh==name)return i;
    throw std::invalid_argument("city not in the current geographic layer");
}
std::size_t EarthAtlas::nearest(Geodetic point) const{
    point.height_m=0;auto p=to_ecef(point);
    double best=std::numeric_limits<double>::max();std::size_t selected=0;
    for(std::size_t i=0;i<cities_.size();++i){
        auto c=cities_[i].location;c.height_m=0;
        auto delta=to_ecef(c)-p;auto r=math::dot(delta,delta);
        if(r<best){best=r;selected=i;}
    }
    return selected;
}
}
