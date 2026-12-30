#include "Editor/GasLab.hpp"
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
using S=physics::GasStudy;
using Scene=S::Scene;
using Plot=S::Plot;
#include "GasCanvas.inl"
struct Limits {
    double low,high;
    double value(const S::Point& p,Plot k)const{
        switch(k){
            case Plot::pressure:return p.p*.001;
            case Plot::density:return p.rho;
            case Plot::temperature:return p.kelvin;
            case Plot::mach:return p.mach;
            default:return p.schlieren;
        }
    }
    COLORREF color(double z)const{
        constexpr std::array<COLORREF,7> colors{RGB(14,22,56),RGB(22,59,109),RGB(25,131,166),
            RGB(79,203,187),RGB(250,222,131),RGB(239,119,63),RGB(173,37,63)};
        double a=6.*std::clamp((z-low)/(high-low),0.,1.);
        int n=std::min(int(a),5);
        auto x=colors[n],y=colors[n+1];
        auto mix=[&](int i,int j){return int(i+(j-i)*(a-n));};
        return RGB(mix(GetRValue(x),GetRValue(y)),mix(GetGValue(x),GetGValue(y)),mix(GetBValue(x),GetBValue(y)));
    }
};
Limits scale(const S& run,Plot mode){
    const double m=S::speeds[run.setting()];
    const auto a=run.flow().inlet();
    const auto q=.5*a.rho*a.u*a.u;
    const double r=std::max(.01,m*m*.7);
    if(mode==Plot::pressure)return run.tube()?Limits{10,100}:Limits{std::max(.1,(a.p-q)*.001),(a.p+1.95*q)*.001};
    if(mode==Plot::mach)return {0.,run.tube()?1.:std::max(.2,m*1.6)};
    if(mode==Plot::density)return run.tube()?Limits{.125,1.}:Limits{std::max(.05,a.rho*(1.-r)),a.rho*(1.+r)};
    if(mode==Plot::temperature)return run.tube()?Limits{180.,550.}:Limits{std::max(50.,288.15-80.*m*m),288.15+77.*m*m};
    return {0.,run.tube()?.15:.18*r};
}
struct Hot {int x,y,w,h,key;};
struct UI {
    S run;
    Canvas d;
    Plot mode=Plot::pressure;
    int probeX=37,probeY=32;
    Str message;
    std::vector<Hot> buttons;
    std::vector<COLORREF> raster;
    explicit UI(S::Project spec):run(std::move(spec)){
        if(run.custom())probeX=30;
    }
    void button(int x,int y,int w,int key,Str label,bool on,bool active=true){
        d.box(x,y,w,36,on?mint:active?RGB(28,50,66):panel);
        d.text(x,y,w,36,label,on?bg:active?ink:dim,0,DT_CENTER);
        if(active)buttons.push_back({x,y,w,36,key});
    }
    void key(int k){
        message.clear();
        const auto current=run.geometry();
        if(k>='1'&&k<='4'){
            const Scene which=Scene(k-'1');
            if(which==Scene::custom&&!run.custom())return;
            run.start(which,which==Scene::custom?0:current==Scene::custom?4:run.setting(),run.fine());
            mode=Plot::pressure;
            probeX=(run.tube()?73:which==Scene::custom?30:37)*(run.fine()?2:1);
            probeY=run.height()/2;
        }else if(k>=VK_F1&&k<=VK_F5)mode=Plot(k-VK_F1);
        else if(k==VK_SPACE||k==VK_ESCAPE){
            if(run.done()&&k==VK_SPACE)run.start(current,run.setting(),run.fine());
            else run.paused=!run.paused||run.done();
        }else if(k=='R')run.start(current,run.setting(),run.fine());
        else if(k=='G'){
            if(!run.paused){message=L"请先按空格暂停，再切换网格";return;}
            bool fine=run.fine();run.precision();
            probeX=fine?probeX/2:probeX*2;probeY=fine?probeY/2:probeY*2;
            message=L"已切换网格，保留守恒量与实验时间";
        }else if(k=='N'){run.paused=true;run.step();}
        else if(k==VK_LEFT||k==VK_RIGHT){
            if(run.tube()||current==Scene::custom)return;
            const int i=(run.setting()+(k==VK_LEFT?4:1))%5;
            run.start(current,i,run.fine());
        }
    }
    void mouse(int x,int y){
        if(x>=X&&y>=Y&&x<X+A&&y<Y+B){
            probeX=(x-X)*run.width()/A;probeY=run.height()-1-(y-Y)*run.height()/B;
            message.clear();return;
        }
        for(auto b:buttons)if(x>=b.x&&x<b.x+b.w&&y>=b.y&&y<b.y+b.h){key(b.key);break;}
    }
    void paint(){
        buttons.clear();
        d.box(0,0,W,H,bg);
        const auto& f=run.flow();
        const auto& t=f.stats();
        const auto p=run.probe(probeX,probeY);
        const auto range=scale(run,mode);
        const int w=run.width(),h=run.height(),cw=A/w;
        d.text(X,13,600,26,L"MAJOTO    /    GAS LAB     ·     R7",mint,5);
        d.text(X,38,480,50,L"可压缩气流实验",ink,4);
        const auto scene=run.geometry();
        button(527,36,115,'1',L"1   圆柱",scene==Scene::cylinder);
        button(650,36,115,'2',L"2   方柱",scene==Scene::block);
        button(773,36,131,'3',L"3   激波管",run.tube());
        if(run.custom())button(912,36,150,'4',L"4   车体投影",scene==Scene::custom);
        d.text(1086,31,318,40,std::format(L"{}   /   {:07.3f} ms",run.done()?L"已结束":run.paused?L"暂停":L"运行中",1000.*t.time),gold,2,DT_RIGHT);
        d.box(X,89,1364,2,edge);
        for(int i=0;i<5;i++)button(X+i*137,105,129,VK_F1+i,std::format(L"F{}   {}",i+1,names[i]),i==int(mode));
        const bool adjustable=!run.tube()&&scene!=Scene::custom;
        button(761,105,45,VK_LEFT,L"‹",false,adjustable);
        d.text(809,105,202,36,run.tube()?L"压强比   10 ∶ 1":std::format(L"来流   Ma {:.2f}",S::speeds[run.setting()]),ink,1,DT_CENTER);
        button(1017,105,45,VK_RIGHT,L"›",false,adjustable);
        d.text(1086,105,316,36,scene==Scene::custom?run.name():std::format(L"{} × {}     /     Δ {:.4f} m",w,h,f.dx()),dim,1,DT_RIGHT);
        raster.resize(w*h);
        for(int j=0;j<h;j++)for(int i=0;i<w;i++){
            auto a=run.probe(i,j);
            const auto color=a.wall?RGB(6,15,23):range.color(range.value(a,mode));
            raster[(h-1-j)*w+i]=RGB(GetBValue(color),GetGValue(color),GetRValue(color));
        }
        BITMAPINFO map{};map.bmiHeader={sizeof(BITMAPINFOHEADER),w,-h,1,32,BI_RGB};
        SetStretchBltMode(d.dc,COLORONCOLOR);
        StretchDIBits(d.dc,X,Y,A,B,0,0,w,h,raster.data(),&map,DIB_RGB_COLORS,SRCCOPY);
        const int px=X+probeX*cw+cw/2,py=Y+(h-1-probeY)*cw+cw/2;
        for(int i=X;i<X+A-6;i+=13)d.line(i,py,i+5,py,RGB(151,192,209));
        for(int i=0;i<2;i++){
            COLORREF color=i?RGB(251,253,253):bg;int l=10-i;
            d.line(px-l,py+1-i,px+l,py+1-i,color);d.line(px+1-i,py-l,px+1-i,py+l,color);
        }
        d.box(X+13,Y+12,256,34,bg);
        d.text(X+24,Y+12,240,34,std::format(L"{}    /    {}    ·    {}",names[int(mode)],units[int(mode)],run.fine()?L"L3":L"L2"),ink,1);
        d.box(1086,Y,316,B,panel);
        d.text(1110,173,270,36,L"采样点   /   点击流场移动",mint,1);
        d.text(1110,210,270,28,std::format(L"x {:.3f} m    y {:.3f} m",(probeX+.5)*f.dx(),(probeY+.5)*f.dx()),dim,5);
        auto pair=[&](int y,Str title,Str value,COLORREF c=ink){
            d.text(1110,y,117,34,title,dim);d.text(1208,y,169,34,value,c,1,DT_RIGHT);
        };
        pair(250,L"静压",p.wall?L"固体":std::format(L"{:.2f} kPa",p.p*.001));
        pair(289,L"密度",p.wall?L"—":std::format(L"{:.4f} kg/m³",p.rho));
        pair(328,L"温度",p.wall?L"—":std::format(L"{:.2f} K",p.kelvin));
        pair(367,L"马赫数",p.wall?L"—":std::format(L"{:.4f}",p.mach));
        pair(406,L"速度 X",p.wall?L"—":std::format(L"{:+.2f} m/s",p.u));
        pair(445,L"速度 Y",p.wall?L"—":std::format(L"{:+.2f} m/s",p.v));
        d.box(1110,494,268,1,edge);
        d.text(1110,505,270,32,run.tube()?L"封闭管   /   质量收支残差":L"水平压力合力   /   单位跨度",mint,1);
        auto error=f.residual();
        d.text(1110,541,275,48,run.tube()?std::format(L"{:.2e} kg/m",error.mass):std::format(L"{:+.3f} kN/m",t.forceX*.001),ink,3);
        pair(591,run.tube()?L"能量残差":L"压差阻力系数",run.tube()?std::format(L"{:.2e} J/m",error.energy):std::format(L"{:.4f}",run.drag()),gold);
        pair(626,L"库朗数",std::format(L"{:.4f}",t.courant));
        for(int i=0;i<A;i++)d.box(X+i,681,1,7,range.color(range.low+(range.high-range.low)*i/(A-1)));
        for(int i=0;i<5;i++){
            const int off=i==0?0:i==4?108:54;
            d.text(X+i*A/4-off,693,108,24,std::format(L"{:.3f}",range.low+(range.high-range.low)*i/4.),dim,5,i==0?DT_LEFT:i==4?DT_RIGHT:DT_CENTER);
        }
        d.box(X,725,A,112,panel);
        d.text(53,730,375,25,std::format(L"横截线    /    {}   {}",names[int(mode)],units[int(mode)]),ink);
        d.text(535,730,511,25,std::format(L"第 {} 步     Δt {:.2f} µs     {:.2f} / {:.2f} ms",t.steps,t.dt*1e6,t.time*1000.,run.duration()*1000.),dim,5,DT_RIGHT);
        bool linked=false;int last=0;
        for(int j=0;j<3;j++)d.line(X,764+30*j,X+A,764+30*j,edge);
        for(int i=0;i<w;i++){
            auto a=run.probe(i,probeY);int x=X+i*cw+cw/2;
            if(a.wall){d.box(x-cw/2,764,cw,60,bg);linked=false;continue;}
            const int u=824-int(60*std::clamp((range.value(a,mode)-range.low)/(range.high-range.low),0.,1.));
            if(linked){d.line(x-cw,last,x,u,mint);d.line(x-cw,last-1,x,u-1,mint);}
            linked=true;last=u;
        }
        d.line(px,760,px,829,gold);
        button(1086,682,155,VK_SPACE,run.done()?L"空格  重播":run.paused?L"空格  继续":L"空格  暂停",true);
        button(1248,682,154,'N',L"N   单步",false,!run.done());
        button(1086,727,155,'G',run.fine()?L"G   切到 L2":L"G   切到 L3",false,run.paused);
        button(1248,727,154,'R',L"R   重置",false);
        d.text(1086,781,316,39,std::format(L"网格   {} × {}    /    {} 格",w,h,w*h),dim,0,DT_CENTER);
        d.box(X,854,1364,1,edge);
        d.text(X,865,972,38,run.tube()?L"激波管   /   左右两侧初压 100 和 10 kPa，观察膨胀波、接触间断和激波。":
            scene==Scene::custom?L"实车模型俯视投影   /   定常来流，二维无黏瞬态结果。未施加到驾驶底盘。":
            L"二维无黏气体   /   箭头切换来流，空格暂停后按 G 切换精度。颜色超出色标时饱和。",dim);
        d.text(975,865,427,38,message.empty()?L"Esc   暂停或继续     ·     Alt + F4   关闭":message,message.empty()?dim:gold,0,DT_RIGHT);
    }
};
void require(bool ok,const char* cause){if(!ok)throw std::runtime_error(cause);}
void checkUI(UI& u){
    u.paint();
    const auto s=u.run.geometry();
    u.mouse(1110,700);require(u.run.paused,"pause");
    u.mouse(422,338);
    require(u.probeX==48&&u.probeY==41,"probe");
    u.paint();
    auto start=u.run.flow().total();
    u.mouse(1130,742);require(u.run.fine()&&u.run.paused&&u.probeX==96,"refine");
    require(start.mass==u.run.flow().total().mass,"refine mass");
    u.key('N');require(u.run.paused&&u.run.flow().stats().steps==1,"single");
    const double time=u.run.time();
    u.key('G');require(!u.run.fine()&&u.run.time()==time,"transfer");
    u.key(VK_ESCAPE);require(!u.run.paused,"resume");
    u.key('G');require(!u.run.fine()&&!u.message.empty(),"lock");
    u.key('R');require(u.run.time()==0.&&u.run.geometry()==s,"reset");
    for(int i=0;i<5;i++){u.key(VK_F1+i);require(u.mode==Plot(i),"plot");}
    u.key('3');require(u.run.tube(),"tube");
    u.key('1');u.key(VK_RIGHT);u.key(VK_LEFT);
    u.key('2');require(u.run.geometry()==Scene::block,"block");
    if(u.run.custom()){u.key('4');u.key(VK_RIGHT);require(u.run.setting()==0,"custom speed");}
    std::cout<<"PASS pause, sensor, L2/L3 transfer, single step, resume, reset, views and shapes\n";
}
void record(UI& u,const fs::path& dir){
    if(!fs::create_directories(dir))throw std::runtime_error("use an unused gas report path");
    checkUI(u);
    std::ofstream summary(dir/"samples.csv");
    summary.exceptions(std::ios::badbit|std::ios::failbit);
    summary<<"case,frame,time,steps,cfl,force_x,force_y,cd,mass_error,x_error,y_error,energy_error,mass,energy,impulse_x,impulse_y,in_mass,in_x,in_y,in_energy,span,dx,width,height\n"<<std::setprecision(17);
    auto capture=[&](const char* name,Scene s,int level,bool high){
        auto& run=u.run;
        run.start(s,level,high);
        std::ofstream data(dir/(Str(L"gas_")+fs::path(name).wstring()+L".bin"),std::ios::binary);
        data.exceptions(std::ios::badbit|std::ios::failbit);
        const int w=run.width(),h=run.height();
        std::vector<float> raw(w*h*4);
        u.probeX=(run.tube()?73:s==Scene::custom?30:37)*(high?2:1);u.probeY=h/2;
        for(int n=0;n<=30;n++){
            run.to(run.duration()*(n/30.));
            const auto& f=run.flow();
            const auto& st=f.stats();
            const auto b=f.residual(),sum=f.total(),in=st.boundaryIn;
            require(std::abs(b.mass)<1e-9*sum.mass&&std::abs(b.energy)<1e-9*sum.energy&&
                std::hypot(b.x,b.y)<1e-9*std::sqrt(sum.mass*sum.energy),"gas imbalance");
            for(int y=0;y<h;y++)for(int x=0;x<w;x++){
                const auto gas=f.solid(x,y)?S::G{}:f.gas(x,y);
                auto p=&raw[4*(y*w+x)];
                p[0]=float(gas.rho);p[1]=float(gas.u);p[2]=float(gas.v);p[3]=float(gas.p);
            }
            data.write(reinterpret_cast<const char*>(raw.data()),std::streamsize(raw.size()*sizeof(float)));
            summary<<name<<','<<n<<','<<st.time<<','<<st.steps<<','<<st.courant<<','<<st.forceX<<','<<st.forceY<<','<<run.drag()
                   <<','<<b.mass<<','<<b.x<<','<<b.y<<','<<b.energy<<','<<sum.mass<<','<<sum.energy<<','<<st.bodyImpulse.x<<','<<st.bodyImpulse.y
                   <<','<<in.mass<<','<<in.x<<','<<in.y<<','<<in.energy<<','<<run.span()<<','<<f.dx()<<','<<w<<','<<h<<'\n';
            if(n==24||n==30){
                u.mode=Plot::pressure;u.paint();
                u.d.save(dir/(std::string(name)+"-"+std::to_string(n)+".png"));
                if(high&&n==30){u.mode=Plot::gradient;u.paint();u.d.save(dir/(std::string(name)+"-edge.png"));}
            }
        }
        require(run.paused&&run.done(),"auto stop");
        data.close();summary.flush();
        std::cout<<"PASS "<<name<<" "<<w<<"x"<<h<<" steps "<<run.flow().stats().steps<<" force "<<run.flow().stats().forceX<<" N/m\n"<<std::flush;
    };
    if(u.run.custom()){
        capture("plan",Scene::custom,0,false);capture("planHi",Scene::custom,0,true);
    }else{
        capture("slow",Scene::cylinder,1,false);
        capture("transonic",Scene::cylinder,2,false);
        capture("sonic",Scene::cylinder,3,false);
        capture("fast",Scene::cylinder,4,false);
        capture("fastHi",Scene::cylinder,4,true);
        capture("square",Scene::block,4,false);
        capture("sod",Scene::tube,0,false);
        capture("sodHi",Scene::tube,0,true);
    }
    summary.close();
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
int gasLab(S::Project project,const fs::path& report,bool verify)try{
    UI view(std::move(project));
    if(!report.empty()){record(view,report);return 0;}
    SetProcessDPIAware();view.paint();
    WNDCLASSW wc{};wc.lpfnWndProc=dispatch;wc.hInstance=GetModuleHandleW(nullptr);
    wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);wc.lpszClassName=L"MAJOTO.GasStudy";
    wc.style=CS_HREDRAW|CS_VREDRAW;
    if(!RegisterClassW(&wc))throw std::runtime_error("gas window class");
    RECT work{};SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);
    const double scaleW=std::min({1.,.95*(work.right-work.left)/W,.90*(work.bottom-work.top)/H});
    RECT area{0,0,LONG(W*scaleW),LONG(H*scaleW)};
    AdjustWindowRect(&area,WS_OVERLAPPEDWINDOW,FALSE);
    const auto hwnd=CreateWindowW(wc.lpszClassName,L"MAJOTO  /  可压缩气流实验",WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT,CW_USEDEFAULT,area.right-area.left,area.bottom-area.top,nullptr,nullptr,wc.hInstance,&view);
    if(!hwnd)throw std::runtime_error("gas window");
    if(verify){
        const auto send=[&](int k){SendMessageW(hwnd,WM_KEYDOWN,k,0);};
        const auto wait=[&](){SendMessageW(hwnd,WM_TIMER,1,0);};
        wait();require(view.run.time()>0.,"timer");
        send(VK_ESCAPE);double t=view.run.time();wait();
        require(view.run.paused&&view.run.time()==t,"escape pause");
        send('G');send('N');require(view.run.fine()&&view.run.time()>t,"quality/single step");
        send('G');send('3');send(VK_F3);send(VK_SPACE);
        require(view.run.tube()&&view.mode==Plot::density,"tube and plot");
        RECT client{};GetClientRect(hwnd,&client);
        SendMessageW(hwnd,WM_LBUTTONDOWN,0,MAKELPARAM(client.right/2,client.bottom/2));
        require(std::abs(view.probeX-85)<=1&&std::abs(view.probeY-26)<=1,"native probe coordinates");
        send('1');send(VK_RIGHT);send('R');
        if(view.run.custom()){send('4');require(view.run.geometry()==Scene::custom,"game projection");}
        while(!view.run.done())wait();
        auto duplicate=view.run;duplicate.start(view.run.geometry(),view.run.setting(),view.run.fine());
        for(int i=1;i<=30;i++)duplicate.to(duplicate.duration()*(i/30.));
        require(view.run.flow().stats().steps==duplicate.flow().stats().steps&&
            view.run.flow().stats().forceX==duplicate.flow().stats().forceX,"window / recording timesteps");
        for(int j=0;j<view.run.height();j++)for(int i=0;i<view.run.width();i++)
            if(!view.run.flow().solid(i,j)){
                const auto a=view.run.flow().gas(i,j),b=duplicate.flow().gas(i,j);
                require(a.p==b.p&&a.rho==b.rho&&a.u==b.u&&a.v==b.v,"window / recording content");
            }
        send(VK_SPACE);require(!view.run.paused&&view.run.time()==0.,"replay");
        DestroyWindow(hwnd);
        std::cout<<"PASS native keys, probe, timer, transfer, replay and exact sample clock\n";
        return 0;
    }
    ShowWindow(hwnd,SW_SHOW);if(!SetTimer(hwnd,1,16,nullptr))throw std::runtime_error("gas timer");
    MSG msg{};while(GetMessageW(&msg,nullptr,0,0)>0){TranslateMessage(&msg);DispatchMessageW(&msg);}
    return int(msg.wParam);
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
