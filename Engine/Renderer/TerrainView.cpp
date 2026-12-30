#include "Renderer/TerrainView.hpp"
#include "Platform/Platform.hpp"
#include <algorithm>
#include <cmath>
#include <format>
#include <numbers>
#include <stdexcept>

namespace ge::render {
using namespace world::space;
using namespace math;
namespace {
constexpr int N=TerrainStream::cells,S=TerrainStream::stride;
constexpr unsigned per_tile=6*(N/S)*(N/S);
constexpr double rad=std::numbers::pi/180.;
std::wstring alphabet(){
    std::wstring s=L"优胜美地谷河山地表近景地形流送海拔米块驻留预取已用方向观测步行空格跳跃拖动转向滚轮升降界面滑动移动视角全屏俯瞰重置保存载入隐层";
    for(wchar_t c=32;c<=126;++c)s+=c;
    return s;
}
}
Vec3 TerrainViewRenderer::local(Stream::Grid g,double height)const{
    return {(g.x-(width_-1)*.5*S)*dx_,height,((height_-1)*.5*S-g.y)*dz_};
}
TerrainViewRenderer::TerrainViewRenderer(Stream& surface,rhi::Device& gpu,rhi::Bytes vs,rhi::Bytes ps):
    surface_(surface),gpu_(gpu),font_(alphabet()){
    auto& l=surface.layout();
    // This preview builds one far mesh. Streaming the physics data does not require a far mesh.
    if(l.columns*l.rows>2048)throw std::length_error("regional preview extent");
    width_=l.columns*N/S+1;height_=l.rows*N/S+1;
    auto spacing=l.cell_metres();dx_=spacing[0];dz_=spacing[1];
    sun_=unit(Vec3{-.78,.52,.36}).value();
    // A low-frequency horizon term shared by all levels. No elevation tiles are pulled in here.
    light_.resize(std::size_t(width_)*height_);
    for(int y=0;y<height_;++y)for(int x=0;x<width_;++x){
        double a=x*S,b=y*S,base=surface.coarse({a,b}),shade=1.;
        for(double d=85.;d<5000.;d*=1.19){
            double i=a+d*sun_.x/dx_,j=b-d*sun_.z/dz_;
            if(i<0||j<0||i>l.columns*N||j>l.rows*N)break;
            auto diff=surface.coarse({i,j})-base-d*sun_.y;
            shade=std::min(shade,std::clamp(.55-diff/(40.+.065*d),.0,1.));
        }
        light_[x+y*width_]=float(shade);
    }
    atlas_=gpu_.texture(font_.atlas);font_.atlas={};
    auto dir=platform::executable_directory()/"Shaders";
    if(vs.empty()!=ps.empty())throw std::invalid_argument("incomplete terrain shaders");
    pipeline_=vs.empty()?gpu_.pipeline(rhi::Pass::solid,platform::read_file(dir/"Terrain.vs.dxil"),platform::read_file(dir/"Terrain.ps.dxil")):
                           gpu_.pipeline(rhi::Pass::solid,vs,ps);
    rhi::Vertex tri[3]{};tri[0].position[0]=-1;tri[0].position[1]=-1;
    tri[1].position[0]=3;tri[1].position[1]=-1;tri[2].position[0]=-1;tri[2].position[1]=3;
    const unsigned indices[]={0,1,2};sky_=gpu_.mesh(tri,indices);
    coarse_=grid(-1);
}
rhi::MeshPtr TerrainViewRenderer::grid(int tile){
    std::vector<rhi::Vertex> vertices;std::vector<unsigned> ix;
    const int cols=surface_.layout().columns,rows=surface_.layout().rows;
    const bool near=tile>=0;const int step=near?1:S;
    const int w=near?N+1:width_,h=near?N+1:height_;
    Stream::Tile key=near?Stream::Tile{tile%cols,tile/cols}:Stream::Tile{};
    vertices.reserve(std::size_t(w)*h);ix.reserve(std::size_t(w-1)*(h-1)*6);
    for(int j=0;j<h;++j)for(int i=0;i<w;++i){
        int x=key.x*N+i*step,y=key.y*N+j*step;
        Stream::Grid g{double(x),double(y)};
        double low=surface_.coarse(g);
        auto p=local(g,near?surface_.detail(key,i,j):low);
        auto a=std::min(x/S,width_-2),b=std::min(y/S,height_-2);
        double fx=x/double(S)-a,fy=y/double(S)-b;
        auto corner=&light_[a+b*width_];
        auto visibility=std::lerp(std::lerp(corner[0],corner[1],fx),std::lerp(corner[width_],corner[width_+1],fx),fy);
        // Sample both resolutions. The same coarse normal is used on each side of the LOD boundary.
        const int xmax=cols*N,ymax=rows*N;
        const double x0=std::max(0,x-S),x1=std::min(xmax,x+S);
        const double y0=std::max(0,y-S),y1=std::min(ymax,y+S);
        const double gx=double(x),gy=double(y);
        float nx=float((surface_.coarse({x0,gy})-surface_.coarse({x1,gy}))/((x1-x0)*dx_));
        float nz=float((surface_.coarse({gx,y1})-surface_.coarse({gx,y0}))/((y1-y0)*dz_));
        float fxn=nx,fzn=nz;
        if(near){
            auto height=[&](int u,int v){
                Stream::Tile t=key;
                if(u<0){--t.x;u+=N;}else if(u>N){++t.x;u-=N;}
                if(v<0){--t.y;v+=N;}else if(v>N){++t.y;v-=N;}
                return surface_.resident(t)?surface_.detail(t,u,v):p.y;
            };
            fxn=float((height(i-1,j)-height(i+1,j))/(2*dx_));
            fzn=float((height(i,j+1)-height(i,j-1))/(2*dz_));
        }
        vertices.push_back({{float(p.x),float(p.y),float(p.z)},{float(low),fxn,fzn},
            {float(visibility),nx,nz,1},{0,0}});
    }
    // Store the far index buffer in tile order. Exclude all near tiles from far draws.
    const unsigned span=N/step;
    for(int y=0;y<(near?1:rows);++y)for(int x=0;x<(near?1:cols);++x)
        for(unsigned j=0;j<span;++j)for(unsigned i=0;i<span;++i){
            unsigned a=(y*span+j)*w+x*span+i,b=a+1,c=a+w,d=c+1;
            ix.insert(ix.end(),{a,b,c,b,d,c});
        }
    return near?gpu_.stream(vertices,ix):gpu_.mesh(vertices,ix);
}
void TerrainViewRenderer::update(Stream::Tile center){
    const int cols=surface_.layout().columns,rows=surface_.layout().rows;
    int id=center.y*cols+center.x;if(center_==id)return;
    std::map<int,rhi::MeshPtr> next;
    for(int y=std::max(0,center.y-1);y<=std::min(rows-1,center.y+1);++y)
        for(int x=std::max(0,center.x-1);x<=std::min(cols-1,center.x+1);++x){
            int k=y*cols+x;
            auto old=near_.find(k);
            // Rebuild a retained tile if an outer edge becomes an interior seam.
            // That edge can now use both sides for the lighting gradient.
            bool seam=old!=near_.end()&&((x==center.x&&x!=center_%cols)||(y==center.y&&y!=center_/cols));
            next.emplace(k,old==near_.end()||seam?grid(k):old->second);
        }
    near_.swap(next);center_=id;
}
// Fixed map cells, independent of the observer, the order of tile loads and the frame rate.
// A 5x5 window extends beyond the 15 m fade. Use only the existing physics neighbourhood.
namespace { constexpr double patchSize=8.; }
void TerrainViewRenderer::ground_cover(){
    const int x=int(std::floor(anchor_.x/patchSize)),z=int(std::floor(anchor_.z/patchSize));
    if(cover_.size()==25&&cover_.begin()->first==std::pair{x-2,z-2})return;
    std::map<std::pair<int,int>,Cover> next;
    for(int i=x-2;i<=x+2;++i)for(int j=z-2;j<=z+2;++j){
        auto key=std::pair{i,j};auto old=cover_.find(key);
        next.emplace(key,old==cover_.end()?grow(i,j):old->second);
    }
    cover_.swap(next);
}
auto TerrainViewRenderer::grow(int cx,int cz)const->Cover{
    unsigned seed=(unsigned(cx)*0x9e3779b9u)^(unsigned(cz)*0x617fda55u);
    auto random=[&]{
        unsigned h=(seed+=0x9e3779b9u);h=(h^(h>>16))*0x7feb352du;h=(h^(h>>15))*0x846ca68bu;
        return double((h^(h>>16))>>8)/16777216.;
    };
    std::vector<rhi::Vertex> verts;
    std::vector<unsigned> ix;
    auto& l=surface_.layout();
    auto vertex=[&](Vec3 base,Vec3 offset,Vec3 color){
        ix.push_back(unsigned(verts.size()));
        verts.push_back({{float(base.x),float(base.y),float(base.z)},
            {float(offset.x),float(offset.y),float(offset.z)},
            {float(color.x),float(color.y),float(color.z),1.f},{0.f,0.f}});
    };
    for(int k=0;k<430;++k){
        double x=(cx+random())*patchSize,z=(cz+random())*patchSize;
        double a=x/dx_+(width_-1)*.5*S,b=(height_-1)*.5*S-z/dz_;
        if(a<0||b<0||a>=l.columns*N||b>=l.rows*N)continue;
        Stream::Tile tile{int(a)/N,int(b)/N};
        if(!surface_.resident(tile))continue;
        int i=int(a)%N,j=int(b)%N;
        double u=a-int(a),v=b-int(b);
        // Match the exact diagonal of grid(), including steep cells and tile seams.
        bool top=u+v>1.;
        double h=surface_.detail(tile,i+top,j+top);
        double dh=surface_.detail(tile,i+1,j)-h,dv=surface_.detail(tile,i,j+1)-h;
        h+=top?dh*(1-v)+dv*(1-u):dh*u+dv*v;
        if(h>2710.||std::hypot(dh,dv)>.55*std::min(dx_,dz_))continue;
        double bed=.5+.22*std::sin(x*1.2+z*.53)+.17*std::cos(z*2.1-x*.64)+.11*std::cos(x*.61-z*.84);
        if(random()>bed*std::clamp((2730.-h)/610.,.12,1.)+.06)continue;
        Vec3 root{x,h-.024,z};
        double size=(.05+.14*random())*(.65+bed*.75);
        Vec3 green=h<1250.?Vec3{.77,.66,.26}:Vec3{.46,.56,.24};
        Vec3 leaf=(green+Vec3{.12,-.04,-.04}*(random()-.5))*(.68+random()*.45);
        double angle=random()*6.28;
        for(int n=0;n<7;++n){
            angle+=2.4;
            Vec3 out{std::cos(angle),0,std::sin(angle)},side{-out.z,0,out.x};
            auto wide=side*(.006+random()*.012);
            auto bottom=out*(random()*.044);
            auto tip=bottom+(Vec3{.15,.55+random()*.6,0}+out*(.17+.61*random()))*size;
            vertex(root,bottom-wide,leaf*.35);vertex(root,bottom+wide,leaf*.35);
            vertex(root,tip,leaf*(.89+.37*random()));
        }
        if(random()<.043){
            Vec3 bud{.025,size*1.28,.02},gold{1.,.63,.08};
            vertex(root,{-.005,0,0},leaf*.42);vertex(root,{.005,0,0},leaf*.42);vertex(root,bud,leaf);
            for(int p=0;p<5;++p){
                double t=p*1.257;
                Vec3 d{std::cos(t)*.023,.014,std::sin(t)*.023},r{-d.z*.68,0,d.x*.68};
                Vec3 petal{1.,.95,.74};
                vertex(root,bud,gold);vertex(root,bud+d+r,petal);vertex(root,bud+d-r,petal);
            }
        }
    }
    if(ix.empty())return {};
    return {gpu_.stream(verts,ix),unsigned(ix.size()/3)};
}
rhi::MeshPtr TerrainViewRenderer::chart(const TerrainView& v,Stream::Tile key){
    ChartLayer hud(font_,double(v.width),double(v.height));
    double d=std::min(v.width/1480.,v.height/870.);
    auto box=[&](double x,double y,double w,double h,unsigned c){hud.tile(x*d,y*d,w*d,h*d,c);};
    auto label=[&](double x,double y,double size,std::wstring_view text,unsigned col){hud.text(x*d,y*d,size*d,text,col);};
    auto& feet=v.walker.feet;
    auto s=surface_.stats();auto W=v.width/d,H=v.height/d;
    box(34,32,354,149,hud.bg);box(34,32,4,149,hud.mint);
    label(57,47,.44,L"M A J O T O      /      U S G S   3 D E P",hud.mint);
    label(57,77,.92,L"优胜美地谷",hud.white);
    label(57,128,.48,std::format(L"{:.5f} N    {:.5f} W",feet.latitude_deg,-feet.longitude_deg),hud.dim);
    box(W-321,32,286,175,hud.bg);
    label(W-299,48,.52,v.lift>0?L"观测    /    YOSEMITE":L"步行    /    YOSEMITE",hud.mint);
    label(W-299,84,.63,std::format(L"海拔   {:.1f}  m",feet.height_m+v.lift+1.68),hud.white);
    label(W-299,120,.49,std::format(L"地形块    {:02} / {:02}      {:03.0f} deg",key.x,key.y,v.walker.heading_deg),hud.dim);
    label(W-299,152,.47,std::format(L"驻留  {} / {}    预取已用  {}",s.resident,s.capacity,s.used),hud.dim);
    auto legend=L"1-3  视角      WASD  移动      空格  跳跃      拖动  转向      滚轮  升降      F5 / F9  保存 / 载入      H  界面";
    double w=hud.text(0,0,.48*d,legend,0,false)/d;
    box((W-w)*.5-22,H-69,w+44,41,hud.bg);
    label((W-w)*.5,H-58,.48,legend,hud.white);
    return gpu_.stream(hud.verts,hud.ix);
}
TerrainStream::Tile TerrainViewRenderer::prepare(Geodetic point,double heading,bool synchronous){
    if(!std::isfinite(point.height_m))throw std::invalid_argument("invalid terrain anchor");
    auto& l=surface_.layout();
    auto g=l.grid(point.latitude_deg,point.longitude_deg);
    if(!g)throw std::out_of_range("camera outside terrain");
    auto key=l.tile(*g);
    surface_.focus(point,heading);
    if(synchronous)surface_.drain();
    update(key);anchor_=local(*g,point.height_m);ground_cover();
    const auto x=std::min(int(g->x/S),width_-2),y=std::min(int(g->y/S),height_-2);
    const auto* samples=&light_[x+y*width_];
    const double u=g->x/S-x,v=g->y/S-y;
    auto light=std::lerp(std::lerp(samples[0],samples[1],u),std::lerp(samples[width_],samples[width_+1],u),v);
    light=std::clamp((light-.02)/.96,0.,1.);
    sky_visibility_=light*light*(3.-2.*light);
    return key;
}
TerrainDrawStats TerrainViewRenderer::layer(const TerrainCamera& c){
    if(center_<0)throw std::logic_error("prepare terrain before drawing");
    if(!(c.tan_x>0 && c.tan_y>0 && c.depth>0 && std::isfinite(c.tan_x+c.tan_y+c.depth)))
        throw std::invalid_argument("invalid terrain projection");
    auto& l=surface_.layout();
    rhi::Draw call{};call.pipeline=pipeline_;call.texture=atlas_;call.mesh=sky_;
    auto& p=call.params;auto write=[&](int pos,Vec3 u){p[pos]=float(u.x);p[pos+1]=float(u.y);p[pos+2]=float(u.z);};
    write(0,c.right);write(4,c.up);write(8,c.forward);write(32,anchor_);write(36,anchor_+c.eye);write(40,sun_);
    if(c.shoe_shadows){
        for(int i=0;i<2;++i){
            auto& shoe=c.shoes[i];
            write(16+i*4,shoe.centre);
            p[19+i*4]=float(std::clamp(1.-shoe.clearance/.19,0.,1.));
        }
    }
    p[39]=float(c.depth);p[43]=c.receive_shadow?1.f:0.f;p[44]=float(c.tan_x);p[45]=float(c.tan_y);
    std::ranges::copy(c.shadow,p.begin()+48);
    p[47]=1;gpu_.draw(call);
    p[47]=0;gpu_.begin_range("Regional terrain");
    TerrainDrawStats stats;
    unsigned start=0;
    auto farRange=[&](unsigned end){
        if(end<=start)return;
        call.mesh=coarse_;call.first_index=start*per_tile;call.index_count=(end-start)*per_tile;
        ++stats.batches;stats.triangles+=call.index_count/3;
        gpu_.draw(call);
    };
    for(auto& [id,part]:near_){
        farRange(id);start=id+1;
        ++stats.batches;stats.triangles+=2*N*N;
        call.mesh=part;call.first_index=call.index_count=0;gpu_.draw(call);
    }
    farRange(l.rows*l.columns);
    p[47]=3;call.first_index=call.index_count=0;
    for(auto& [cell,grass]:cover_)if(grass.mesh){
        call.mesh=grass.mesh;gpu_.draw(call);
        ++stats.batches;stats.triangles+=grass.triangles;
    }
    gpu_.end_range();return stats;
}
rhi::Image TerrainViewRenderer::draw(const TerrainView& v){
    auto key=prepare(v.walker.feet,v.walker.heading_deg,v.capture);
    TerrainCamera c;
    auto a=v.walker.heading_deg*rad,b=v.walker.pitch_deg*rad;
    c.right={std::cos(a),0.,std::sin(a)};
    c.forward={std::sin(a)*std::cos(b),std::sin(b),-std::cos(a)*std::cos(b)};
    c.up=cross(c.right,c.forward);c.eye.y=v.lift+1.68;
    c.tan_y=v.lift>0?.47f:.58f;c.tan_x=float(c.tan_y)*float(v.width)/float(v.height);
    auto hud=v.hud?chart(v,key):nullptr;
    gpu_.begin({.61f,.77f,.93f,1.f});layer(c);
    if(hud){rhi::Draw call{pipeline_,hud,atlas_};call.params[47]=2;gpu_.draw(call);}
    return gpu_.end(v.capture,v.vsync&&!v.capture);
}
}
