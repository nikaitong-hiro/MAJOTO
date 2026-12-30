#include "Editor/VolumeLab.hpp"
#include "Physics/VolumeBalance.hpp"
#include "Platform/Platform.hpp"
#include <windows.h>
#include <windowsx.h>
#include <array>
#include <algorithm>
#include <chrono>
#include <fstream>
#include <format>
#include <iostream>
#include <iomanip>
#include <memory>
#include <string_view>

namespace ge::editor {
namespace {
namespace fs=std::filesystem;
using S=physics::VolumeStudy;
using F=S::F;
using I=F::I;
using Scene=S::Scene;
#include "GasCanvas.inl"
void require(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}

struct Range {
    double ref,width;
    int mode;
    double read(F::Gas q)const{
        switch(mode){
            case 0:return (q.p-101325.)*.001;
            case 1:return F::mach(q);
            case 2:return q.rho;
            default:return F::temperature(q);
        }
    }
    COLORREF color(double v)const{
        // Symmetric logarithmic contrast reveals both weak wakes and steep shocks.
        constexpr std::array<COLORREF,9> colors{
            RGB(164,245,242),RGB(23,180,217),RGB(27,100,161),RGB(24,59,98),RGB(18,37,56),
            RGB(120,56,52),RGB(222,90,44),RGB(255,172,67),RGB(255,245,188)};
        double a=4.+4.*std::clamp(std::asinh(12.*(v-ref)/width)/std::asinh(12.),-1.,1.);
        int n=std::min(int(a),7);
        auto x=colors[n],y=colors[n+1];
        auto mix=[&](int i,int j){return int(i+(j-i)*(a-n));};
        return RGB(mix(GetRValue(x),GetRValue(y)),mix(GetGValue(x),GetGValue(y)),mix(GetBValue(x),GetBValue(y)));
    }
};
Range scale(const S& s,int mode){
    auto a=s.flow().config().air;
    double m=F::mach(a);
    const double q=.5*a.rho*(a.v.x*a.v.x+a.v.z*a.v.z);
    Range r{0,0,mode};
    r.ref=r.read(a);
    if(s.scene()==Scene::custom)r.width=std::array{9.,.11,.08,8.}[mode];
    else r.width=mode==0?q*.001*1.6:mode==1?m:mode==2?q*a.rho/a.p:F::temperature(a)*.28*m*m;
    return r;
}
struct Cut {int x,y,w,h,u,v,s;const wchar_t* name;};
constexpr std::array cuts{
    Cut{32,136,784,280,0,1,2,L"XY   /   侧视"},
    Cut{848,136,560,280,2,1,0,L"ZY   /   横截面"},
    Cut{32,470,560,400,0,2,1,L"XZ   /   俯视"}
};
constexpr std::array axes{L"X",L"Y",L"Z"};
struct Hot {int x,y,w,h,key;};
struct UI {
    S run;
    Canvas d;
    int mode=0;
    I probe{};
    std::vector<Hot> buttons;
    explicit UI(S::Project project):run(std::move(project)){center();}
    void center(){
        const auto dims=run.flow().config().cells;
        const int n=run.fine()?2:1;
        probe=run.scene()==Scene::custom?I{dims[0]/2,3*n,dims[2]/2}:I{22*n,10*n,20*n};
    }
#include "VolumeLoads.inl"
#include "VolumeWake.inl"
#include "VolumeBalance.inl"
    Cut fit(Cut c)const{
        // Match horizontal and vertical scale after padding the flow domain.
        if(!run.expanded())return c;
        auto n=run.flow().config().cells;
        const double s=std::min(double(c.w)/n[c.u],double(c.h)/n[c.v]);
        const int w=int(std::round(s*n[c.u])),h=int(std::round(s*n[c.v]));
        c.x+=(c.w-w)/2;c.y+=(c.h-h)/2;c.w=w;c.h=h;return c;
    }
    void key(int k){
        if(k=='Z'){nextGrid();return;}
        if(k=='Y'&&run.scene()==Scene::custom){
            compareWindows=!(inspect&&trend&&compareWindows);inspect=trend=true;return;
        }
        if(k=='W'){compareWindows=false;wakeStudy();return;}
        if(k=='A'||k=='Q'||k=='V'||(k>='1'&&k<='3'))compareWindows=false;
        if(k=='X'||k=='O'){switchDomain(k=='O');return;}
        if(k=='Q'&&run.scene()==Scene::custom){trend=!(trend&&inspect);inspect=true;return;}
        if(k=='E'&&run.scene()==Scene::custom){
            if(run.durationMs<=60000-960){run.durationMs+=960;run.paused=false;inspect=trend=true;}
            return;
        }
        if(k=='K'){changeGeometry();return;}
        if(k=='M'){changeMethod();return;}
        if(k=='A'){inspect=!inspect;trend=false;return;}
        if(k=='V'){studyPreset();return;}
        if((k>='1'&&k<='3')||k=='I'||k=='H'||k=='L'||k=='P'||k=='D'||k==VK_LEFT||k==VK_RIGHT)
            reference.clear();
        auto reset=[&](){run.start(run.scene(),run.fine());};
        if(k==VK_ESCAPE)run.paused=true;
        if(k==VK_SPACE||k==VK_RETURN){
            if(run.done())reset();else run.paused=!run.paused;
        }
        if(k=='R')reset();
        if(k=='N'){run.paused=true;run.step();}
        if(k=='G'){
            bool was=run.fine();
            if(run.transfer()){
                reference.clear();
                for(int& i:probe)i=was?i/2:i*2;
            }
        }
        if(k>='1'&&k<='3'&&(k!='3'||run.custom())){
            trend=false;run.start(Scene(k-'1'),run.fine());center();
        }
        if(k=='I'){run.viscous=!run.viscous;if(!run.viscous)run.heated=false;reset();}
        if(k=='H'){run.heated=!run.heated;run.viscous=true;reset();}
        if(k==VK_LEFT||k==VK_RIGHT){
            run.wind=std::clamp(run.wind+(k==VK_LEFT?-4:4),-24,24);reset();
        }
        if(k>=VK_F1&&k<=VK_F4)mode=k-VK_F1;
        if(k=='C')center();
        if(k=='D')run.changeAxis();
        if(k=='L'){run.durationMs=run.durationMs==S::frames?160:S::frames;reset();}
#if MAJOTO_HAS_FLOWBOX
        if(k=='P'&&run.scene()==Scene::custom){run.projected=!run.projected;reset();}
#endif
    }
    void mouse(int x,int y){
        for(auto b:buttons)if(x>=b.x&&x<b.x+b.w&&y>=b.y&&y<b.y+b.h){key(b.key);return;}
        const auto n=run.flow().config().cells;
        for(auto src:cuts){auto c=fit(src);if(x>=c.x&&x<c.x+c.w&&y>=c.y&&y<c.y+c.h){
            probe[c.u]=(x-c.x)*n[c.u]/c.w;
            probe[c.v]=n[c.v]-1-(y-c.y)*n[c.v]/c.h;inspect=false;return;
        }}
    }
    void draw(Cut c,Range r){
        const auto& f=run.flow();
        auto [x,y,w,h,u,v,s,name]=c;
        auto n=f.config().cells;
        d.text(x,y-32,w,28,name,ink,1);
        d.text(x,y-32,w,28,std::format(L"{}   {:.2f} m     /    {}  ×  {}",axes[s],
            (probe[s]+.5)*f.config().dx,n[u],n[v]),dim,0,DT_RIGHT);
        auto rect=fit(c);x=rect.x;y=rect.y;w=rect.w;h=rect.h;
        std::vector<uint32_t> cells(n[u]*n[v]);
        I p=probe;
        for(int j=0;j<n[v];j++)for(int i=0;i<n[u];i++){
            p[u]=i;p[v]=n[v]-1-j;
            COLORREF value=f.solid(p)?RGB(140,161,175):r.color(r.read(f.gas(p)));
            cells[j*n[u]+i]=RGB(GetBValue(value),GetGValue(value),GetRValue(value));
        }
        BITMAPINFO info{};info.bmiHeader={sizeof(BITMAPINFOHEADER),n[u],-n[v],1,32,BI_RGB};
        StretchDIBits(d.dc,x,y,w,h,0,0,n[u],n[v],cells.data(),&info,DIB_RGB_COLORS,SRCCOPY);
        const int a=x+(2*probe[u]+1)*w/(2*n[u]),b=y+h-(2*probe[v]+1)*h/(2*n[v]);
        for(int i=x;i<x+w-5;i+=12)d.line(i,b,i+5,b,mint);
        for(int i=y;i<y+h-5;i+=12)d.line(a,i,a,i+5,mint);
        d.box(a-4,b-4,9,9,bg);d.box(a-2,b-2,5,5,mint);
    }
    void paint(){
        d.box(0,0,W,H,bg);buttons.clear();
        const auto& f=run.flow();const auto& st=f.stats();
        const auto n=f.config().cells;auto r=scale(run,mode);
        auto button=[&](int x,int y,int w,int k,const Str& label,bool active=false){
            buttons.push_back({x,y,w,34,k});d.box(x,y,w,34,active?mint:panel);
            d.text(x,y,w,34,label,active?bg:ink,0,DT_CENTER);
        };
        d.text(32,13,300,40,L"MAJOTO   /   三维气流",ink,2);
        button(302,18,130,'L',std::format(L"L    {} ms",run.durationMs),run.durationMs>10);
        d.text(32,58,303,35,run.title(),mint,1);
        if(run.scene()==Scene::custom)button(302,58,130,'D',run.side()?L"D   侧向 +Z":L"D   正向 +X",true);
        for(int i=0;i<4;i++)button(451+i*114,18,107,VK_F1+i,
            std::format(L"F{}   {}",i+1,i==0?L"表压":names[i]),mode==i);
        button(964,18,130,VK_SPACE,run.done()?L"空格   重播":run.paused?L"空格   继续":L"空格   暂停",!run.paused);
        button(1103,18,92,'N',L"N   单步");
        button(1204,18,204,'G',run.measured()?L"先按 K 切回投影外形":run.fine()?L"G   降采样  ·  需暂停":L"G   加密  ·  需暂停",run.paused);
        d.text(451,58,450,34,std::format(L"{:.3f} / {} ms    第 {} 步    CFL {:.3f}",run.time()*1000.,run.durationMs,st.steps,st.courant),ink,1);
        d.text(902,58,506,34,std::format(L"{} × {} × {}     /     {:.4f} m      ·      Ma {:.3f}",
            n[0],n[1],n[2],f.config().dx,F::mach(f.config().air)),dim,1,DT_RIGHT);
        d.box(32,96,1376,2,edge);d.box(32,96,int(1376*run.time()*1000./run.durationMs),2,mint);
        for(auto c:cuts)draw(c,r);
        if(inspect&&trend&&compareWindows&&run.scene()==Scene::custom)paintBalance();
        else if(inspect&&trend)paintTrend();else if(inspect)paintLoads();else{
            d.text(622,434,370,32,L"探针   /   单击任意切面联动",mint,1);
            d.text(976,434,430,32,std::format(L"网格   {}   ·   {}   ·   {}",probe[0],probe[1],probe[2]),dim,0,DT_RIGHT);
            d.box(622,470,786,80,panel);
            if(f.solid(probe)){
                d.text(640,478,700,34,L"当前探针位于固体内部",ink,2);
                d.text(640,511,700,30,L"灰色区域为几何边界。单击周围气体可查看读数，C 回到中心。",dim);
            }else{
                auto p=f.gas(probe);
                d.text(640,477,760,35,std::format(L"{:.3f} kPa      Ma {:.4f}      {:.3f} kg/m³      {:.2f} K",
                    p.p*.001,F::mach(p),p.rho,F::temperature(p)),ink,2);
                d.text(640,512,760,30,std::format(L"速度  X / Y / Z     {:+.2f}     {:+.2f}     {:+.2f}  m/s",p.v.x,p.v.y,p.v.z),dim);
            }
            auto row=[&](int y,const Str& label,F::V vec,COLORREF col,int digits){
                d.text(622,y,201,33,label,col,1);
                int x=822;
                for(double val:{vec.x,vec.y,vec.z}){
                    d.text(x,y,180,33,std::format(L"{:+.{}f}",val,digits),col,1,DT_RIGHT);x+=200;
                }
            };
            d.text(622,557,320,34,L"瞬态载荷  /  上一步均值",dim);
            for(int i=0;i<3;i++)d.text(822+200*i,557,180,34,axes[i],dim,1,DT_RIGHT);
            row(590,L"压差力   N",st.last.pressure,ink,2);
            row(623,L"黏性力   N",st.last.viscous,ink,5);
            row(656,L"总力   N",st.last.force(),mint,2);
            row(689,L"力矩   N·m",st.last.torque,ink,2);
            d.line(622,727,1408,727,edge);
            d.text(622,734,785,33,std::format(L"入壁热流   {:+.3f} W       横向分量   {:+} m/s       {}",
                st.last.watts,run.wind,run.viscous?(run.heated?L"330 K 热壁":L"绝热壁 · 黏性"):L"无黏 · 滑移"),gold,1);
        }
        for(int i=0;i<786;i++){
            auto val=r.ref+r.width*std::sinh((i/392.5-1.)*std::asinh(12.))/12.;
            d.box(622+i,774,1,11,r.color(val));
        }
        for(int i=0;i<3;i++)d.text(622+262*i,788,262,32,
            std::format(L"{:.3f} {}",r.ref+(i-1)*r.width,units[mode]),dim,0,i==0?DT_LEFT:i==1?DT_CENTER:DT_RIGHT);
        button(622,836,88,'1',L"1  球体",run.scene()==Scene::sphere);
        button(717,836,88,'2',L"2  方体",run.scene()==Scene::block);
        if(run.custom())button(812,836,88,'3',L"3  载具",run.scene()==Scene::custom);
        button(907,836,97,'I',L"I   黏性",run.viscous);
        button(1011,836,97,'H',L"H   热壁",run.heated);
        button(1115,836,85,VK_LEFT,L"←   −4");
        button(1207,836,85,VK_RIGHT,L"→   +4");
        button(1299,836,109,'R',L"R   重置");
        const auto vel=f.config().air.v,force=st.last.force();
        const double along=(force.x*vel.x+force.z*vel.z)/std::hypot(vel.x,vel.z);
        const bool gridKeys=run.scene()==Scene::custom&&run.hasDetail();
        button(32,878,gridKeys?143:203,'M',std::format(L"M   {}",name(run.reconstruction)),run.reconstruction!=Method::standard);
        button(gridKeys?182:243,878,gridKeys?124:151,'A',inspect?L"A   回到探针":L"A   载荷曲线",inspect);
        if(gridKeys){
            button(313,878,98,'Z',L"Z   换网格");
            button(418,878,115,'V',L"V   240 ms",run.durationMs==240);
            button(540,878,75,'Y',L"Y   对照",compareWindows&&inspect&&trend);
        }else if(run.custom())button(402,878,190,'V',L"V   载具长测  240 ms",run.durationMs==240);
        if(run.scene()==Scene::custom&&run.hasDetail()){
            button(622,878,202,'K',run.measured()?L"K   模型外形  /  加密":L"K   投影外形  /  对照",run.measured());
            button(832,878,132,'W',L"W   960 ms",run.durationMs==960);
            button(972,878,78,'X',run.expanded()?L"X 扩大":L"X 原域",run.expanded()&&!run.outer());
            button(1054,878,61,'O',L"O 远",run.outer());
        }else d.text(622,878,485,34,std::format(L"沿来流力 {:+.2f} N     ·     改工况重算     ·     Esc 暂停",along),dim);
#if MAJOTO_HAS_FLOWBOX
        if(run.scene()==Scene::custom)button(1120,878,137,'P',run.projected?L"P   预处理":L"P   均匀气流",run.projected);
#endif
        if(run.scene()==Scene::custom){
            button(1264,878,68,'Q',L"Q   窗",trend&&inspect);
            button(1339,878,69,'E',L"E   续");
        }
    }
};

void record(UI& view,const fs::path& dir){
    require(fs::create_directories(dir),"use a new output directory");
    auto& s=view.run;
    std::ofstream log(dir/"history.csv");
    log.exceptions(std::ios::failbit|std::ios::badbit);
    log<<"case,frame,nx,ny,nz,dx,wind,air_x,air_z,mu,k,wall_k,t,steps,dt,cfl,retries,cpu_ms,solid,"
        "px,py,pz,vx,vy,vz,tx,ty,tz,watts,ix,iy,iz,joules,mass,mx,my,mz,energy,"
        "in_mass,in_mx,in_my,in_mz,in_energy,err_mass,err_mx,err_my,err_mz,err_energy\n";
    log<<std::setprecision(17);
    auto collect=[&](std::string tag,bool high,int wind,bool viscous,bool heat){
        s.viscous=viscous;s.heated=heat;s.wind=wind;s.start(s.scene(),high);
        const auto& f=s.flow();
        auto p=f.config();
        auto [nx,ny,nz]=p.cells;
        std::vector<std::array<float,5>> field(nx*ny*nz);
        double cost=0;
        for(int frame=0;frame<=S::frames;frame++){
            using namespace std::chrono;
            auto begin=steady_clock::now();
            s.to(frame);
            cost+=duration<double,std::milli>(steady_clock::now()-begin).count();
            int solid=0;
            for(int z=0;z<nz;z++)for(int y=0;y<ny;y++)for(int x=0;x<nx;x++){
                if(f.solid({x,y,z})){solid++;continue;}
                auto a=f.gas({x,y,z});
                field[(z*ny+y)*nx+x]={float(a.rho),float(a.v.x),float(a.v.y),float(a.v.z),float(a.p)};
            }
            if(!high||frame==S::frames){
                std::ofstream file(dir/std::format("{}-{}.bin",tag,frame),std::ios::binary);
                file.exceptions(std::ios::failbit|std::ios::badbit);
                file.write(reinterpret_cast<const char*>(field.data()),field.size()*sizeof(field[0]));file.close();
            }
            const auto& st=f.stats();
            log<<tag<<','<<frame<<','<<nx<<','<<ny<<','<<nz<<','<<p.dx<<','<<wind<<','<<p.air.v.x<<','<<p.air.v.z<<','<<p.mu<<','
               <<p.conductivity<<','<<p.wallKelvin<<','<<st.time<<','<<st.steps<<','<<st.dt<<','
               <<st.courant<<','<<st.retries<<','<<cost<<','<<solid;
            auto vec=[&](F::V a){log<<','<<a.x<<','<<a.y<<','<<a.z;};
            vec(st.last.pressure);vec(st.last.viscous);vec(st.last.torque);log<<','<<st.last.watts;
            vec(st.integrated.force());log<<','<<st.integrated.watts;
            for(auto a:{f.total(),st.boundaryIn,f.residual()}){log<<','<<a.mass;vec(a.momentum);log<<','<<a.energy;}
            log<<'\n';log.flush();
        }
        view.center();view.mode=0;view.paint();view.d.save(dir/(tag+".png"));
        std::cout<<tag<<" steps "<<f.stats().steps<<" elapsed ms "<<cost<<" Fx "<<f.stats().last.force().x<<std::endl;
    };
    collect("base",false,0,true,false);
    collect("slip",false,0,false,false);
    collect("wind",false,12,true,false);
    collect("warm",false,0,true,true);
    collect("fine",true,0,true,false);
}
LRESULT CALLBACK dispatch(HWND hwnd,UINT message,WPARAM key,LPARAM l)try{
    UI* u=reinterpret_cast<UI*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
    if(message==WM_NCCREATE){
        u=static_cast<UI*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(u));
    }
    if(!u)return DefWindowProcW(hwnd,message,key,l);
    RECT area{};GetClientRect(hwnd,&area);
    const int w=std::max(1,int(area.right)),h=std::max(1,int(area.bottom));
    const double z=std::min(double(w)/W,double(h)/H);
    const int a=std::max(1,int(W*z)),b=std::max(1,int(H*z)),x=(w-a)/2,y=(h-b)/2;
    switch(message){
        case WM_ERASEBKGND:return 1;
        case WM_PAINT:{
            PAINTSTRUCT ps{};auto dc=BeginPaint(hwnd,&ps);
            FillRect(dc,&area,(HBRUSH)GetStockObject(BLACK_BRUSH));
            SetStretchBltMode(dc,HALFTONE);SetBrushOrgEx(dc,0,0,nullptr);
            StretchBlt(dc,x,y,a,b,u->d.dc,0,0,W,H,SRCCOPY);EndPaint(hwnd,&ps);
            return 0;
        }
        case WM_KEYDOWN:
            if(!(l&(1LL<<30))||key=='N')u->key(int(key));break;
        case WM_LBUTTONDOWN:u->mouse((GET_X_LPARAM(l)-x)*W/a,(GET_Y_LPARAM(l)-y)*H/b);break;
        case WM_TIMER:{
            if(IsIconic(hwnd)||u->run.paused)return 0;
            using namespace std::chrono;
            const auto end=steady_clock::now()+milliseconds(10);
            for(int i=0;i<4&&!u->run.done();i++){
                u->run.step();
                if(steady_clock::now()>end)break;
            }
            break;
        }
        case WM_DESTROY:PostQuitMessage(0);return 0;
        default:return DefWindowProcW(hwnd,message,key,l);
    }
    u->paint();InvalidateRect(hwnd,nullptr,FALSE);return 0;
}catch(const std::exception& e){
    KillTimer(hwnd,1);MessageBoxA(hwnd,e.what(),"MAJOTO",MB_ICONERROR);
    PostQuitMessage(1);return 0;
}
}
int volumeLab(S::Project project,const fs::path& report,bool verify,bool analyze,bool detail,int wake,GridRun grid)try{
    UI view(std::move(project));
    if(grid!=GridRun::none){
        require(view.run.hasDetail()&&view.run.side(),"crosswind vehicle required");
        view.gridStudy(grid==GridRun::coarse?UI::Grid::coarse:grid==GridRun::split?
            UI::Grid::split:UI::Grid::measured,grid==GridRun::wide||grid==GridRun::outer,grid==GridRun::outer);
        if(!report.empty()){
            require(fs::create_directories(report),"new grid directory");
            std::ofstream log(report/"balance.csv");
            log.exceptions(std::ios::failbit|std::ios::badbit);
            log<<"ms,window192,window960,spread960,rms960,fx,fy,fz,mx,my,mz,flushed,quiet\n"<<std::setprecision(17);
            for(int ms:{0,191,192,959,960,1152,1344,1536,1728,1920}){
                view.run.to(ms);
                auto w=view.balance();auto f=w.mean.force();auto m=w.mean.torque;
                log<<ms<<','<<w.recent.mean<<','<<w.axial<<','<<w.spread<<','<<w.rms<<','
                   <<f.x<<','<<f.y<<','<<f.z<<','<<m.x<<','<<m.y<<','<<m.z<<','<<w.flushed<<','<<w.quiet<<'\n';
                log.flush();
                if(ms==0||ms==960||ms==1920){
                    view.paint();view.d.save(report/std::format("grid-{}.png",ms));
                }
            }
            require(view.run.done()&&view.run.paused&&view.balance().flushed,"long interval");
            view.key('Y');view.paint();view.d.save(report/"short.png");
            log.close();return 0;
        }
    }else if(wake){
        require(view.run.hasDetail()&&(wake==1||wake==2),"missing axial geometry");
        if(wake==2)view.key('X');
        view.key('W');
        if(!report.empty()){
            require(fs::create_directories(report),"new wake directory");
            std::ofstream log(report/"native.csv");
            log.exceptions(std::ios::failbit|std::ios::badbit);
            log<<"ms,steps,area,blockage,transit_ms,window40,mean192,spread,rms,cd,complete,flushed,quiet\n"<<std::setprecision(17);
            for(int ms:{0,40,191,192,240,480,768,832,896,960}){
                view.run.to(ms);const auto& sec=view.section();
                const auto avg=view.along(view.run.window().mean.force());
                auto w=view.recent();
                require(w.complete==(ms>=192)&&view.run.measured()&&view.run.fine()&&
                        view.run.expanded()==(wake==2),"bad long sample");
                log<<ms<<','<<view.run.flow().stats().steps<<','<<sec.area<<','<<sec.blockage<<','
                   <<sec.transitMs()<<','<<avg<<','<<w.mean<<','<<w.spread<<','<<w.rms<<','
                   <<sec.coefficient(w.mean)<<','<<w.complete<<','<<w.flushed<<','<<w.quiet<<'\n';log.flush();
                if(ms==0||ms==240||ms==768||ms==960){
                    view.paint();view.d.save(report/std::format("wake-{}.png",ms));
                }
            }
            require(view.run.done()&&view.run.paused,"long completion");
            view.key('E');require(!view.run.paused&&view.run.durationMs==1920,"continue");
            view.run.to(961);require(view.run.history().size()==962&&view.recent().begin==769,"dropped continuation");
            view.key('X');require(view.run.time()==0.&&view.reference.size()==922&&view.run.expanded()!=(wake==2),"domain reference");
            view.run.to(40);view.paint();view.d.save(report/"overlay.png");
            log.close();return 0;
        }
    }else if(detail){
        require(view.run.hasDetail(),"missing measured mask");
        view.key('V');view.key('K');
        if(!report.empty()){
            require(fs::create_directories(report),"new geometry output folder");
            std::ofstream log(report/"native.csv");
            log.exceptions(std::ios::failbit|std::ios::badbit);
            log<<"ms,force,pressure,shear,adjustment\n"<<std::setprecision(17);
            for(int ms:{0,40,80,160,240}){
                view.run.to(ms);auto a=view.run.window().mean;
                require(view.run.measured()&&view.run.fine(),"wrong hull");
                log<<ms<<','<<view.along(a.force())<<','<<view.along(a.pressure)<<','<<view.along(a.viscous)
                   <<','<<view.along(a.faceAdjust)<<'\n';
                view.paint();view.d.save(report/std::format("shape-{}.png",ms));
            }
            view.key('K');require(!view.run.measured()&&view.run.fine()&&view.run.time()==0.
                &&view.reference.size()==201&&view.savedMeasured,"geometry overlay");
            view.run.to(40);view.paint();view.d.save(report/"reference.png");
            log.close();return 0;
        }
    }else if(analyze){
        require(view.run.custom(),"analysis vehicle");
        view.key('V');
        if(!report.empty()){
            require(fs::create_directories(report),"new analysis directory");
            std::ofstream log(report/"native.csv");
            log.exceptions(std::ios::failbit|std::ios::badbit);
            log<<std::setprecision(17)<<"method,ms,mean_N,pressure_N,adjustment_N,viscous_N\n";
            for(int test=0;test<3;test++){
                if(test>0)view.key('M');
                for(int ms:{0,39,40,80,160,240}){
                    view.run.to(ms);
                    auto w=view.run.window();
                    require(w.beginMs==std::max(ms-40,0)&&w.endMs==ms,"native window");
                    view.paint();
                    log<<int(view.run.reconstruction)<<','<<ms<<','<<view.along(w.mean.force())<<','
                       <<view.along(w.mean.pressure)<<','<<view.along(w.mean.faceAdjust)<<','<<view.along(w.mean.viscous)<<'\n';
                    if(ms==240)view.d.save(report/std::format("method-{}.png",int(view.run.reconstruction)));
                }
            }
            view.key('A');view.paint();view.d.save(report/"probe.png");
            require(!view.inspect&&view.reference.size()==201,"archive comparison");
            log.close();return 0;
        }
    }
    if(!report.empty()){record(view,report);return 0;}
    SetProcessDPIAware();view.paint();
    WNDCLASSW wc{};wc.lpfnWndProc=dispatch;wc.hInstance=GetModuleHandleW(nullptr);
    wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);wc.lpszClassName=L"MAJOTO.VolumeStudy";
    wc.style=CS_HREDRAW|CS_VREDRAW;
    if(!RegisterClassW(&wc))throw std::runtime_error("gas window class");
    RECT work{};SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);
    const double scaleW=std::min({1.,.95*(work.right-work.left)/W,.90*(work.bottom-work.top)/H});
    RECT area{0,0,LONG(W*scaleW),LONG(H*scaleW)};
    AdjustWindowRect(&area,WS_OVERLAPPEDWINDOW,FALSE);
    const auto hwnd=CreateWindowW(wc.lpszClassName,L"MAJOTO  /  三维气流实验",WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT,CW_USEDEFAULT,area.right-area.left,area.bottom-area.top,nullptr,nullptr,wc.hInstance,&view);
    if(!hwnd)throw std::runtime_error("gas window");
    if(verify){
        const auto send=[&](int k){SendMessageW(hwnd,WM_KEYDOWN,k,0);};
        const auto wait=[&](){SendMessageW(hwnd,WM_TIMER,1,0);};
        wait();require(view.run.time()>0.,"timer");
        send('G');require(!view.run.fine(),"transfer during run");
        send(VK_ESCAPE);double t=view.run.time();wait();
        require(view.run.paused&&view.run.time()==t,"pause");
        send('G');send('N');require(view.run.fine()&&view.run.time()>t,"refine / step");
        send('G');send('2');send(VK_F4);send('H');send(VK_RIGHT);
        require(view.mode==3&&view.run.heated&&view.run.wind==4&&view.run.scene()==Scene::block,"conditions");
        send('I');require(!view.run.heated&&!view.run.viscous,"inviscid heat");
        send('I');send(VK_LEFT);send(VK_F1);
        RECT client{};GetClientRect(hwnd,&client);
        auto scale=std::min(double(client.right)/W,double(client.bottom)/H);
        auto click=[&](int x,int y){
            int i=int((client.right-W*scale)/2+x*scale),j=int((client.bottom-H*scale)/2+y*scale);
            SendMessageW(hwnd,WM_LBUTTONDOWN,0,MAKELPARAM(i,j));
        };
        click(179,255);require(view.probe==I{10,11,20},"side");
        click(939,381);require(view.probe==I{10,2,6},"cross");
        click(357,675);require(view.probe==I{32,2,19},"top");
        click(644,850);require(view.run.scene()==Scene::sphere,"scene click");
        if(view.run.custom()){
            send('3');require(view.run.scene()==Scene::custom,"game mask");
            const auto before=view.run.flow().config().air.v;
            send('D');const auto after=view.run.flow().config().air.v;
            require(after.x==before.z&&after.z==before.x&&after.z>0.,"rotate freestream");
            send('D');require(view.run.flow().config().air.v.x==before.x,"restore freestream");
        }
        send('L');require(view.run.durationMs==160,"extend");
#if MAJOTO_HAS_FLOWBOX
        if(view.run.custom()){
            send('P');view.run.to(11);
            require(view.run.projected&&view.run.after<.01&&view.run.time()>.01&&!view.run.done(),"prepared");
            send('P');require(view.run.time()==0.&&!view.run.projected,"uniform reset");
        }
#endif
        send('L');require(view.run.durationMs==10,"short");
        click(298,897);require(view.inspect,"analysis button");
        click(143,897);require(view.run.reconstruction==UI::Method::interior,"select reconstruction");
        send('M');send('M');require(view.run.reconstruction==UI::Method::standard,"restore solver");
        if(view.run.custom()){
            click(490,892);
            require(view.inspect&&view.run.durationMs==240&&view.run.scene()==Scene::custom,"long study");
            view.run.to(41);
            auto a=view.run.window();
            require(a.beginMs==1&&a.endMs==41&&view.series().size()==2,"moving average window");
            const auto expected=view.along(a.mean.force())*.001;
            send('M');
            require(view.reference.size()==2&&std::abs(view.reference.back().mean-expected)<1e-10&&
                view.run.time()==0.&&view.run.window().endMs==0,"remember matched reference");
            send('M');view.run.to(2);send(VK_ESCAPE);send('G');
            require(view.reference.empty()&&view.run.history().size()==1,"clear history on remesh");
            send('N');send('G');require(view.run.history().empty(),"partial interval invalidated");
            view.run.to(4);require(view.run.window().beginMs==3,"ignore mixed interval");
            send('L');require(view.run.durationMs==10,"long to short");
            if(view.run.hasDetail()){
                click(725,894);
                require(view.run.measured()&&view.run.fine()&&view.run.time()==0.&&view.reference.empty(),"mesh selection");
                send(VK_ESCAPE);send('G');require(view.run.measured()&&view.run.fine(),"non-nested transfer");
                send('K');require(view.run.fine()&&!view.run.measured(),"restore nested geometry");
                send(VK_ESCAPE);send('G');require(!view.run.fine(),"restore standard grid");
                std::cout<<"PASS measured geometry restart and transfer protection\n";
                click(1034,894);require(view.run.expanded()&&!view.run.fine()&&view.probe==I{34,3,26},"expand flow domain");
                click(898,894);
                require(view.inspect&&view.trend&&view.run.measured()&&view.run.expanded()&&view.run.durationMs==960
                    &&view.probe==I{68,6,52}&&view.section().area>0.,"wake preset");
                auto rec=view.fit(cuts[2]);
                view.mouse(rec.x+rec.w-1,rec.y);
                require(view.probe==I{135,6,103}&&!view.inspect,"padded probe");
                send('Q');require(view.trend&&view.inspect,"statistics view");
                send('C');view.run.to(1);const auto t0=view.run.time();send('E');
                require(view.run.durationMs==1920&&view.run.time()==t0&&!view.run.paused,"extend current study");
                send('O');require(view.run.outer()&&view.run.expanded()&&view.probe==I{80,6,62},"outer flow domain");
                send('O');require(!view.run.outer()&&view.run.expanded()&&view.probe==I{68,6,52},"wide flow domain");
                send('X');require(!view.run.expanded()&&view.probe==I{56,6,40}&&view.run.time()==0.,"restore flow domain");
                send('Q');require(!view.trend&&view.inspect,"back to loads");
                click(578,896);
                require(view.compareWindows&&view.trend&&view.inspect,"two windows");
                click(360,896);
                require(!view.run.fine()&&view.run.time()==0.&&view.run.durationMs==1920&&view.compareWindows&&
                    view.reference.empty()&&view.probe==I{28,3,20},"coarse preset");
                const auto projected=view.section().area;
                send('Z');require(view.run.fine()&&!view.run.measured()&&view.section().area==projected,"split preset");
                send('Z');require(view.run.measured()&&view.run.fine()&&view.probe==I{56,6,40},"model preset");
                send('Y');require(!view.compareWindows&&view.trend,"restore short window");
                std::cout<<"PASS 192/960 ms panel, independent nested and measured presets\n";
                send('K');send(VK_ESCAPE);send('G');send('L');
                require(view.run.durationMs==10&&!view.run.measured()&&!view.run.fine(),"restore wake setup");
                std::cout<<"PASS padded mask, adjusted probe, 960 ms preset, continuation and clean restart\n";
            }
        }
        click(179,255);require(!view.inspect,"probe dismisses chart");
        std::cout<<"PASS reconstruction selector, matching moving averages and reset on grid change\n";
        send('R');
        while(!view.run.done())wait();
        auto repeat=view.run;repeat.start(repeat.scene());
        for(int i=1;i<=S::frames;i++)repeat.to(i);
        const auto& a=view.run.flow();const auto& b=repeat.flow();
        require(a.stats().steps==b.stats().steps&&a.stats().last.force().x==b.stats().last.force().x,"timing");
        for(int z=0;z<S::nz;z++)for(int y=0;y<S::ny;y++)for(int x=0;x<S::nx;x++){
            I p{x,y,z};if(a.solid(p))continue;
            auto u=a.gas(p),v=b.gas(p);
            require(u.rho==v.rho&&u.p==v.p&&u.v.x==v.v.x&&u.v.y==v.v.y&&u.v.z==v.v.z,"replay");
        }
        send(VK_SPACE);require(!view.run.paused&&view.run.time()==0.,"replay");
        DestroyWindow(hwnd);
        std::cout<<"PASS 3D native keys, three linked probes, timer, transfer, replay and exact sample clock\n";
        return 0;
    }
    ShowWindow(hwnd,SW_SHOW);if(!SetTimer(hwnd,1,16,nullptr))throw std::runtime_error("gas timer");
    MSG msg{};while(GetMessageW(&msg,nullptr,0,0)>0){TranslateMessage(&msg);DispatchMessageW(&msg);}
    return int(msg.wParam);
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
