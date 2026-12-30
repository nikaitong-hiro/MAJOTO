#include "World/TerrainStream.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <fstream>
#include <future>
#include <numbers>
#include <stdexcept>

namespace ge::world::space {
namespace {
using Tile=TerrainStream::Tile;
using Grid=TerrainStream::Grid;
using Layout=TerrainStream::Layout;
constexpr int N=TerrainStream::cells,P=N+1,S=TerrainStream::stride;
using Samples=std::array<std::int16_t,P*P>;
static_assert(std::endian::native==std::endian::little && sizeof(Samples)==TerrainStream::tile_bytes);
void require(bool ok){if(!ok)throw std::invalid_argument("invalid MJT1 terrain data or coordinates");}
void read(std::ifstream& file,void* dst,std::size_t n){
    if(!file.read(static_cast<char*>(dst),std::streamsize(n)))throw std::runtime_error("missing or truncated terrain data");
}
std::uint32_t crc(const Samples& samples){
    static constexpr auto table=[]{
        std::array<std::uint32_t,256> t{};
        for(unsigned i=0;i<t.size();++i){
            auto v=i;for(int j=0;j<8;++j)v=(v>>1)^((v&1)?0xedb88320u:0u);t[i]=v;
        }
        return t;
    }();
    unsigned v=~0u;
    for(auto b:std::as_bytes(std::span(samples)))v=table[(v^std::to_integer<unsigned>(b))&255u]^(v>>8);
    return ~v;
}
// Same diagonal as the GPU grid, including points on the last row/column.
double plane(const std::int16_t* values,int w,int h,Grid p){
    require(p.x>=0&&p.x<=w-1&&p.y>=0&&p.y<=h-1);
    const int i=std::min(int(p.x),w-2),j=std::min(int(p.y),h-2);
    const auto a=values+j*w+i;
    const double x=p.x-i,y=p.y-j;
    return .1*(x+y<=1.?a[0]+x*(a[1]-a[0])+y*(a[w]-a[0]):
        a[w+1]+(1-x)*(a[w]-a[w+1])+(1-y)*(a[1]-a[w+1]));
}
struct Page {
    Tile key;
    std::shared_ptr<Samples> samples;
    bool ahead{};
};
using Pages=std::vector<Page>;
auto find(const Pages& pages,Tile key){
    return std::ranges::find(pages,key,&Page::key);
}
bool valid(const Layout& l,Tile k){return k.x>=0&&k.y>=0&&k.x<l.columns&&k.y<l.rows;}
struct Dataset {
    std::filesystem::path name;
    Layout layout;
    std::vector<std::int16_t> low;
    int width{},height{};
    explicit Dataset(std::filesystem::path source):name(std::move(source)){
        std::ifstream f(name,std::ios::binary);
        std::array<std::uint32_t,4> header{},tail{};
        read(f,header.data(),16);
        require(header[0]==0x31544a4d&&header[1]&&header[1]<=256&&header[2]&&header[2]<=256&&header[3]==N);
        auto& l=layout;l.columns=int(header[1]);l.rows=int(header[2]);
        for(auto* coord:{&l.south,&l.west,&l.dx,&l.dy})read(f,coord,sizeof(double));
        read(f,tail.data(),16);
        require(tail==std::array<std::uint32_t,4>{96,0,0,0}&&l.dx>0&&l.dy>0&&
                l.south>=-90&&l.south+l.rows*N*l.dy<=90&&l.west>=-180&&l.west+l.columns*N*l.dx<=180);
        require(std::filesystem::file_size(name)==64+std::uintmax_t(l.columns)*l.rows*(sizeof(Samples)+4));
        auto preview=name;preview.replace_extension(".low");
        width=l.columns*N/S+1;height=l.rows*N/S+1;
        require(std::filesystem::file_size(preview)==std::uintmax_t(width)*height*2);
        low.resize(std::size_t(width)*height);
        std::ifstream small(preview,std::ios::binary);read(small,low.data(),low.size()*2);
    }
    Page load(Tile k)const{
        require(valid(layout,k));
        std::ifstream f(name,std::ios::binary);
        f.seekg(std::streamoff(64+(k.x+k.y*layout.columns)*(sizeof(Samples)+4)));
        auto buffer=std::make_shared<Samples>();std::uint32_t expected{};
        read(f,&expected,4);read(f,buffer->data(),sizeof(Samples));
        if(crc(*buffer)!=expected)throw std::runtime_error("terrain tile CRC mismatch");
        for(int y=0;y<=N;y+=S)for(int x=0;x<=N;x+=S)
            require(low[((k.y*N+y)/S)*width+(k.x*N+x)/S]==(*buffer)[y*P+x]);
        return {k,std::move(buffer),false};
    }
};
void edges(const Pages& pages){
    for(const auto& a:pages)for(const auto& b:pages){
        if(a.key.x+1==b.key.x&&a.key.y==b.key.y)
            for(int i=0;i<=N;++i)require((*a.samples)[i*P+N]==(*b.samples)[i*P]);
        if(a.key.y+1==b.key.y&&a.key.x==b.key.x)
            require(std::equal(a.samples->end()-P,a.samples->end(),b.samples->begin()));
    }
}
}
std::optional<Grid> TerrainStream::Layout::grid(double lat,double lon)const{
    require(std::isfinite(lat)&&std::isfinite(lon)&&std::abs(lat)<=90&&std::abs(lon)<=180);
    const double x=(lon-west)/dx,y=(lat-south)/dy;
    if(x< -1.e-8||y< -1.e-8||x>columns*N+1.e-8||y>rows*N+1.e-8)return {};
    return Grid{std::clamp(x,0.,double(columns*N)),std::clamp(y,0.,double(rows*N))};
}
Tile TerrainStream::Layout::tile(Grid p)const{
    require(p.x>=0&&p.y>=0&&p.x<=columns*N&&p.y<=rows*N);
    return {std::min(int(p.x)/N,columns-1),std::min(int(p.y)/N,rows-1)};
}

struct TerrainStream::Impl {
    Dataset dataset;
    Stats counts;
    Pages cache;
    std::vector<Tile> ahead;
    std::optional<Tile> center;
    int sector=-1;
    bool deferred=false;
    std::future<Pages> pending;
    explicit Impl(std::filesystem::path path,std::size_t capacity):dataset(std::move(path)){
        require(capacity>=9&&capacity<=12);counts.capacity=capacity;
    }
    // The dataset outlives pending. No worker ever touches the published pages.
    void collect(bool wait){
        if(!pending.valid()||(!wait&&pending.wait_for(std::chrono::seconds(0))!=std::future_status::ready))return;
        counts.in_flight=0;
        try{
            auto result=pending.get();counts.reads+=result.size();
            for(auto& page:result){
                if(cache.size()>=counts.capacity||find(cache,page.key)!=cache.end()||
                   std::ranges::find(ahead,page.key)==ahead.end()){++counts.discarded;continue;}
                page.ahead=true;cache.push_back(std::move(page));++counts.prefetched;
            }
        }catch(...){++counts.faults;} // Demand loads are retried synchronously and report errors.
    }
    void launch(){
        deferred=pending.valid();
        if(deferred)return;
        std::vector<Tile> work;
        for(auto key:ahead)if(find(cache,key)==cache.end())work.push_back(key);
        if(work.empty())return;
        try{
            pending=std::async(std::launch::async,[this,work]{
                Pages pages;for(auto key:work)pages.push_back(dataset.load(key));return pages;
            });
            counts.in_flight=work.size();
        }catch(const std::system_error&){++counts.faults;}
    }
};
TerrainStream::TerrainStream(std::filesystem::path file,std::size_t capacity):
    data_(std::make_unique<Impl>(std::move(file),capacity)){}
TerrainStream::~TerrainStream()=default;
const Layout& TerrainStream::layout()const{return data_->dataset.layout;}
TerrainStream::Stats TerrainStream::stats()const{
    auto out=data_->counts;out.resident=data_->cache.size();return out;
}
bool TerrainStream::resident(Tile key)const{return find(data_->cache,key)!=data_->cache.end();}
void TerrainStream::drain(){
    auto& d=*data_;d.collect(true);
    if(d.deferred){d.launch();d.collect(true);}
}
void TerrainStream::focus(Geodetic position,double heading){
    auto& d=*data_;
    const auto grid=layout().grid(position.latitude_deg,position.longitude_deg);
    require(grid.has_value()&&std::isfinite(heading));
    Tile key=layout().tile(*grid);
    int sector=(int(std::floor(std::remainder(heading,360.)/90.+.5))+4)%4;
    d.collect(false);
    if(key==d.center&&sector==d.sector){
        if(d.deferred&&!d.pending.valid())d.launch();
        return;
    }
    constexpr Tile dir[]={{0,1},{1,0},{0,-1},{-1,0}};
    auto v=dir[sector];
    std::vector<Tile> ahead;
    for(int shift:{0,-1,1}){
        Tile next{key.x+2*v.x+shift*v.y,key.y+2*v.y-shift*v.x};
        if(valid(layout(),next)&&ahead.size()<d.counts.capacity-9)ahead.push_back(next);
    }
    Pages next;next.reserve(d.counts.capacity);unsigned used=0;
    for(int y=-1;y<=1;++y)for(int x=-1;x<=1;++x){
        Tile k{key.x+x,key.y+y};if(!valid(layout(),k))continue;
        auto it=find(d.cache,k);
        if(it!=d.cache.end()){
            if(it->ahead)++used;
            next.push_back({k,it->samples,false});
        }else{
            next.push_back(d.dataset.load(k));++d.counts.reads;
        }
    }
    edges(next);
    for(auto k:ahead){
        auto it=find(d.cache,k);
        if(it!=d.cache.end())next.push_back({k,it->samples,true});
    }
    d.cache.swap(next);d.ahead.swap(ahead);d.center=key;d.sector=sector;
    d.counts.used+=used;d.launch();
}
double TerrainStream::coarse(Grid p)const{
    const auto& src=data_->dataset;return plane(src.low.data(),src.width,src.height,{p.x/S,p.y/S});
}
std::array<double,2> TerrainStream::Layout::cell_metres()const{
    const double x=columns*N*.5,y=rows*N*.5;
    auto point=[&](double i,double j){return to_ecef(location({i,j}));};
    auto center=point(x,y);
    return {math::length(point(x+1,y)-center),math::length(point(x,y+1)-center)};
}
auto TerrainStream::contact_patch(Geodetic anchor)const->ContactPatch{
    auto& l=layout();
    auto g=l.grid(anchor.latitude_deg,anchor.longitude_deg);
    require(g && std::isfinite(anchor.height_m));
    const int x0=std::max(0,int(g->x)-1),y0=std::max(0,int(g->y)-1);
    ContactPatch p;
    p.width_=std::min(l.columns*N,int(g->x)+2)-x0+1;
    p.height_=std::min(l.rows*N,int(g->y)+2)-y0+1;
    p.origin_={g->x-x0,g->y-y0};p.datum_=anchor.height_m;
    auto [dx,dz]=l.cell_metres();p.dx_=dx;p.dz_=dz;
    for(int j=0;j<p.height_;++j)for(int i=0;i<p.width_;++i){
        int x=x0+i,y=y0+j;
        Tile t=l.tile({double(x),double(y)});
        auto page=find(data_->cache,t);
        if(page==data_->cache.end()||page->ahead)throw std::logic_error("contact patch outside active terrain");
        p.samples_[j*p.width_+i]=(*page->samples)[(y-t.y*N)*P+x-t.x*N];
    }
    return p;
}
std::optional<double> TerrainStream::ContactPatch::height(double east,double south)const{
    Grid p{origin_.x+east/dx_,origin_.y-south/dz_};
    if(!(p.x>=0&&p.y>=0&&p.x<=width_-1&&p.y<=height_-1))return {};
    return plane(samples_.data(),width_,height_,p)-datum_;
}
double TerrainStream::camera_distance(Geodetic anchor,math::Vec3 from,math::Vec3 to,double clearance){
    const auto& l=layout();
    auto g=l.grid(anchor.latitude_deg,anchor.longitude_deg);
    auto [dx,dz]=l.cell_metres();
    const auto move=to-from;
    double distance=math::length(move);
    require(g && std::isfinite(anchor.height_m) && std::isfinite(distance) &&
            std::isfinite(math::length(from)) && std::isfinite(clearance) && clearance>=0 && dx>0 && dz>0);
    if(distance==0.)return 0.;
    double x=g->x+from.x/dx,y=g->y-from.z/dz,u=move.x/dx,v=-move.z/dz;
    double last=1.;
    auto limit=[&](double p,double d,double max){
        if(p<0||p>max)last=0.;
        else if(d>0.)last=std::min(last,(max-p)/d);
        else if(d<0.)last=std::min(last,-p/d);
    };
    limit(x,u,l.columns*N);limit(y,v,l.rows*N);
    if(last<=0.)return 0.;
    // Horizontal/vertical grid lines and the x+y diagonals partition the ray
    // into affine height intervals. Checking just their ends cannot skip a ridge.
    std::vector<double> cuts{last};
    auto split=[&](double a,double d){
        const auto b=a+last*d;
        for(double k=std::floor(std::min(a,b))+1.;k<std::max(a,b);k+=1.)cuts.push_back((k-a)/d);
    };
    split(x,u);split(y,v);split(x+y,u+v);
    std::ranges::sort(cuts);
    auto gap=[&](double t){
        auto geo=l.location({x+u*t,y+v*t});
        auto h=ground(geo.latitude_deg,geo.longitude_deg);
        return h.land?anchor.height_m+from.y+t*move.y-h.meters-clearance:-1.e-6;
    };
    double start=0.,a=gap(0.);
    if(a<=0.)return 0.;
    for(auto t:cuts){
        double b=gap(t);
        if(b<=0.)return distance*std::lerp(start,t,a/(a-b));
        start=t;a=b;
    }
    return distance*last;
}
double TerrainStream::detail(Tile key,int x,int y)const{
    auto it=find(data_->cache,key);require(it!=data_->cache.end()&&x>=0&&y>=0&&x<=N&&y<=N);
    return (*it->samples)[x+y*P]*.1;
}
Ground TerrainStream::ground(double lat,double lon){
    auto point=layout().grid(lat,lon);
    if(!point)return {0.,false};
    const auto k=layout().tile(*point);
    auto it=find(data_->cache,k);
    if(it==data_->cache.end()||it->ahead){
        focus({lat,lon,0.},data_->sector<0?0.:90.*data_->sector);
        it=find(data_->cache,k);
    }
    return {plane(it->samples->data(),P,P,{point->x-k.x*N,point->y-k.y*N}),true};
}
}
