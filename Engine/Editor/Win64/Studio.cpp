#include "Editor/Document.hpp"
#include "Editor/Models.hpp"
#include "Editor/AirPanel.hpp"
#include "Physics/FlightSystems.hpp"
#include "Core/Diagnostics.hpp"
#include "Renderer/Viewport.hpp"
#include "World/Flood.hpp"
#include "World/Isotopes.hpp"
#include "Platform/Platform.hpp"
#include <Windows.h>
#include <windowsx.h>
#include <algorithm>
#include <cmath>
#include <format>
#include <iostream>
#include <numbers>
#include <optional>
#include <sstream>
#include <thread>

namespace ge::editor {
namespace {
using namespace scene;
using namespace std::literals;
namespace fs=std::filesystem;
constexpr COLORREF rgb(unsigned x){return RGB((x>>16)&255,(x>>8)&255,x&255);}
constexpr COLORREF panel=rgb(0x1c222b), edge=rgb(0x303945), outer=rgb(0x10151c),dark=rgb(0x151a22),
    active=rgb(0x173e40),bright=rgb(0xe4ebf5),muted=rgb(0x96a6ba),mint=rgb(0x64e3c4),gold=rgb(0xf5bc66),blue=rgb(0x81b8ff);
std::wstring wide(std::string_view s){
    int n=MultiByteToWideChar(CP_UTF8,0,s.data(),int(s.size()),nullptr,0);
    std::wstring out(n,0);
    MultiByteToWideChar(CP_UTF8,0,s.data(),int(s.size()),out.data(),n);
    return out;
}
std::wstring kind(Kind k){
    switch(k){
    case Kind::valley:return L"河谷地形";
    case Kind::bridge:return L"悬索桥";
    case Kind::pier:return L"桥墩";
    case Kind::boulder:return L"滚石";
    case Kind::sign:return L"路牌";
    default:return L"碎片";
    }
}
struct Bitmap {
    HDC dc{};
    HBITMAP bmp{};
    HGDIOBJ old{};
    BYTE* pixels{};
    int w,h;
    Bitmap(int width,int height):w(width),h(height){
        BITMAPINFO b{};
        b.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);b.bmiHeader.biWidth=w;b.bmiHeader.biHeight=-h;
        b.bmiHeader.biPlanes=1;b.bmiHeader.biBitCount=32;
        dc=CreateCompatibleDC(nullptr);
        bmp=CreateDIBSection(dc,&b,DIB_RGB_COLORS,reinterpret_cast<void**>(&pixels),nullptr,0);
        if(!bmp || !dc) throw std::runtime_error("editor bitmap allocation failed");
        old=SelectObject(dc,bmp);SetBkMode(dc,TRANSPARENT);
    }
    ~Bitmap(){SelectObject(dc,old);DeleteObject(bmp);DeleteDC(dc);}
    rhi::Image image() const{
        GdiFlush();
        rhi::Image result{unsigned(w),unsigned(h),std::vector<BYTE>(size_t(w)*h*4)};
        for(size_t i=0;i<result.rgba.size();i+=4){
            result.rgba[i]=pixels[i+2];result.rgba[i+1]=pixels[i+1];result.rgba[i+2]=pixels[i];result.rgba[i+3]=255;
        }
        return result;
    }
};
struct Box {
    int x,y,w,h;
    RECT rect() const{return {x,y,x+w,y+h};}
    bool has(int a,int b) const{return a>=x && a<x+w && b>=y && b<y+h;}
};
enum Action {none,save=1,publish,undo,redo,play,stop,collision,shadows,reset,focus,experiment,quality,single,
    look,material,performance,flow_toggle,assistant,try_plan,accept_plan,deny_plan,disconnect_models,
    send_request,export_header,dam_trial,dam_divert,dam_save,dam_load,
    iso_trial,iso_detector,iso_generator,iso_micro,iso_fission,iso_fusion,iso_transport,iso_fast,iso_distance_down,iso_distance_up,iso_shield,
    iso_online,iso_cooling,iso_policy,iso_catch,iso_save,iso_load,terrain_trial,airport_trial,gas_trial,volume_trial,num_toggle,num_slow,num_fast,num_model,num_fault,
    num_step,num_run,num_reset,num_store,num_recall,num_source,task_button=60,select=100,property=500};
struct Hit {Box box;int action;};
struct FieldEdit {Box box;std::wstring label;double value;int index;};
double& field(Record& o,int n){
    auto& t=o.transform;
    double* v[]={&t.position.x,&t.position.y,&t.position.z,&t.size.x,&t.size.y,&t.size.z,&t.yaw,
        &o.body.velocity.x,&o.body.velocity.y,&o.body.velocity.z,&o.body.mass,&o.body.strength};
    if(n<0 || n>=int(std::size(v))) throw std::logic_error("field index");
    return *v[n];
}
struct Studio {
    Document doc;
    fs::path source,output;
    HWND parent{},edit{};
    WNDPROC original{};
    platform::Window* view{};
    render::Frame frame;
    std::optional<physics::Lab> lab;
    render::Camera prior;
    render::Camera prior_scene;
    bool profiling=false;
    rhi::Profile perf;
    std::uint64_t material_revision=UINT64_MAX;
    double remainder{};
    int w=1536,h=900;
    static constexpr int top=64,left=224,right=302,bottom=158,bar=40;
    std::vector<Hit> hits;
    std::vector<FieldEdit> fields;
    std::wstring note=L"就绪",adapter;
    std::array<HFONT,5> fonts{};
    std::optional<int> editing;
    unsigned fps{};
    int hover=none;
    bool open=true,hidden=false,closing=false,terrain_verified=false;
    explicit Studio(assets::Package p,fs::path file,bool capture):doc(std::move(p)),source(file),output(file.parent_path()/"ValleyBridge.gpk"),hidden(capture){
        const int sizes[]={13,15,17,20,13};
        for(int i=0;i<5;++i) fonts[i]=CreateFontW(-sizes[i],0,0,0,i==2 || i==3?650:400,0,0,0,DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,i==4?L"Consolas":L"Microsoft YaHei UI");
    }
    ~Studio(){
        if(parent) DestroyWindow(parent);
        for(auto font:fonts) DeleteObject(font);
    }
    Box viewport() const{return {left+1,top+bar,w-left-right-2,h-top-bar-bottom};}
    void redraw(){InvalidateRect(parent,nullptr,FALSE);}
    void layout(){
        if(!view) return;
        auto b=viewport();
        if(b.w>0 && b.h>0) view->embed(parent,b.x,b.y,b.w,b.h);
        if(graph_open || ai_open) ShowWindow(static_cast<HWND>(view->surface().handle),SW_HIDE);
        if(ai_open) position_prompt();
    }
    void fill(HDC dc,Box b,COLORREF color,int round=0){
        auto r=b.rect();
        auto brush=CreateSolidBrush(color);
        if(round){
            auto prev=SelectObject(dc,brush);auto pen=SelectObject(dc,GetStockObject(NULL_PEN));
            RoundRect(dc,r.left,r.top,r.right,r.bottom,round,round);
            SelectObject(dc,prev);SelectObject(dc,pen);
        }else FillRect(dc,&r,brush);
        DeleteObject(brush);
    }
    void text(HDC dc,Box b,std::wstring_view s,COLORREF color=bright,int font=1,UINT align=DT_LEFT){
        auto r=b.rect();
        auto prev=SelectObject(dc,fonts[font]);SetTextColor(dc,color);
        DrawTextW(dc,s.data(),int(s.size()),&r,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX|align);
        SelectObject(dc,prev);
    }
    #include "NumericPanel.inl"
    #include "Flow.inl"
    #include "Assistant.inl"
    #include "FloodPanel.inl"
    #include "IsotopePanel.inl"
    void draw(HDC dc){
        hits.clear();fields.clear();
        if(ai_open){draw_assistant(dc);return;}
        if(graph_open){draw_flow(dc);return;}
        bool enabled=doc.mode()==Mode::edit && !lab;
        auto add=[&](Box b,int action){hits.push_back({b,action});};
        auto button=[&](Box b,int id,std::wstring_view name,bool on=false,bool allowed=true){
            if(allowed) add(b,id);
            fill(dc,b,on?(hover==id?rgb(0x91fada):mint):allowed && hover==id?rgb(0x465568):edge,8);
            text(dc,b,name,!allowed?rgb(0x67788b):on?dark:bright,0,DT_CENTER);
        };
        fill(dc,{0,0,w,h},outer);
        fill(dc,{0,0,w,top-1},panel);
        fill(dc,{0,top,left,h-top-29},panel);
        int rx=w-right;
        fill(dc,{rx,top,right,h-top-29},panel);
        fill(dc,{left+1,top,rx-left-2,bar},dark);
        fill(dc,{left+1,h-bottom+1,rx-left-2,bottom-31},panel);
        // Toolbar and the three faces of the engine mark.
        auto poly=[&](std::array<POINT,4> pts,COLORREF c){
            auto brush=CreateSolidBrush(c);
            auto previous=SelectObject(dc,brush),pen=SelectObject(dc,GetStockObject(NULL_PEN));
            Polygon(dc,pts.data(),4);
            SelectObject(dc,previous);SelectObject(dc,pen);DeleteObject(brush);
        };
        poly({{{18,24},{33,16},{48,24},{33,32}}},mint);
        poly({{{18,26},{32,34},{32,49},{18,41}}},rgb(0x35a99c));
        poly({{{34,34},{48,26},{48,41},{34,49}}},rgb(0x4586aa));
        text(dc,{60,0,154,top},L"MAJOTO",bright,3);
        if(isotope){draw_isotopes(dc,rx,button);return;}
        if(flood){draw_flood(dc,rx,button);return;}
        if(lab){
            auto& s=lab->state();
            const bool paused=lab->paused(),fine=s.mode==physics::Mode::precision;
            button({left+12,15,94,34},experiment,L"‹ 返回场景");
            button({left+114,15,109,34},quality,fine?L"切至实时":L"切至高精度",false,paused);
            button({left+231,15,65,34},single,L"单步",false,paused && s.tick<240);
            button({left+326,13,108,38},play,paused?(s.tick==240?L"重新运行":L"▶   运行"):L"Ⅱ   暂停",true);
            button({left+443,13,68,38},stop,L"■  重置");
            text(dc,{w-290,0,266,top},L"Physics Lab    /    "+wide(MAJOTO_UI_VERSION),muted,1,DT_RIGHT);
            text(dc,{18,top+4,190,42},L"物理实验室",bright,2);
            fill(dc,{0,top+46,left,1},edge);
            int ly=top+60;
            auto item=[&](std::wstring_view title,std::wstring subtitle){
                text(dc,{18,ly,left-32,28},title,bright,1);
                text(dc,{18,ly+27,left-32,23},subtitle,muted,0);
                ly+=66;
            };
            item(L"01    自由落体",std::format(L"高度    {:.4f} m",s.drop.position.y));
            item(L"02    单摆",std::format(L"约束长度    {:.5f} m",math::length(s.pendulum.position)));
            item(L"03    断裂试件",s.rigid.broken?L"连接已断开":L"连接完好");
            item(L"04    钉挂布料",std::format(L"边长误差    {:.4f}%",100*s.cloth.stretch()));
            item(L"05    浅水池",std::format(L"总水量    {:.6f} m³",s.pool.totals().h));
            text(dc,{left+15,top,240,bar},L"实验视口    /    3D",muted,0);
            button({rx-154,top+6,64,28},shadows,L"阴影",frame.shadows);
            button({rx-82,top+6,68,28},reset,L"复位");
            text(dc,{rx+18,top+4,230,42},L"求解器状态",bright,2);
            fill(dc,{rx,top+46,right,1},edge);
            int ry=top+55;
            auto line=[&](std::wstring_view name,std::wstring value,COLORREF color=bright){
                text(dc,{rx+18,ry,122,36},name,muted,0);
                text(dc,{rx+132,ry,148,36},value,color,1,DT_RIGHT);
                ry+=39;
            };
            line(L"精度模式",fine?L"高精度":L"实时",mint);
            line(L"状态",paused?L"暂停":L"运行中",mint);
            line(L"模拟步长",fine?L"1 / 480 s":L"1 / 120 s");
            line(L"布料迭代 / 子步",fine?L"10":L"5");
            line(L"水池网格",std::to_wstring(s.pool.cells.size()));
            line(L"最小水深",std::format(L"{:.5f} m",std::ranges::min(s.pool.cells,{},&physics::Cell::h).h));
            ry+=12;fill(dc,{rx+18,ry,right-40,1},edge);ry+=14;
            line(L"最大接触冲量",std::format(L"{:.2f} N·s",s.rigid.peak_impulse),gold);
            line(L"试件断裂次数",std::to_wstring(s.events));
            line(L"对照组断裂次数",std::to_wstring(s.control_events));
            line(L"断裂时间",s.events?std::format(L"{:.6f} s",s.impact_time):L"—");
            text(dc,{rx+18,ry+24,right-40,35},L"暂停后可切换精度或单步推进",muted,0);
            int by=h-bottom;
            text(dc,{left+18,by+9,210,36},L"模拟时间",bright,1);
            text(dc,{rx-255,by+9,235,36},std::format(L"{:.3f} s   /   2.000 s",s.tick/120.),mint,4,DT_RIGHT);
            int width=rx-left-38;
            fill(dc,{left+18,by+61,width,6},edge);
            fill(dc,{left+18,by+61,int(width*s.tick/240),6},mint);
            for(int i=0;i<=4;++i){
                int pos=left+18+(width-6)*i/4;
                fill(dc,{pos,by+55,3,18},i*60<=s.tick?mint:muted);
                text(dc,{pos-15,by+78,35,27},std::to_wstring(i*60),muted,4,DT_CENTER);
            }
            fill(dc,{0,h-29,w,29},dark);
            text(dc,{16,h-29,w-30,29},note,mint,0);
            return;
        }
        button({left+12,15,68,34},save,L"保存",false,enabled);
        button({left+87,15,92,34},publish,L"生成运行包",false,enabled);
        button({left+194,15,58,34},undo,L"撤销",false,doc.can_undo());
        button({left+259,15,58,34},redo,L"重做",false,doc.can_redo());
        int px=std::max(left+335,w/2-83);
        button({px,13,105,38},play,enabled?L"▶   试玩":doc.mode()==Mode::play?L"Ⅱ   暂停":L"▶   继续",true);
        button({px+112,13,64,38},stop,L"■  重置",false,!enabled);
        text(dc,{w-294,0,270,top},source.filename().wstring()+(doc.dirty()?L"   ·   未保存":L"    /    "+wide(MAJOTO_UI_VERSION)),doc.dirty()?gold:muted,1,DT_RIGHT);
#if MAJOTO_HAS_GASVOLUME
        button({15,h-376,70,31},airport_trial,L"机场",false,enabled);
        button({90,h-376,56,31},gas_trial,L"2D 流",false,enabled);
        button({151,h-376,58,31},volume_trial,L"3D 流",false,enabled);
#elif MAJOTO_HAS_GASFLOW
        button({15,h-376,94,31},airport_trial,L"东屿机场",false,enabled);
        button({114,h-376,left-129,31},gas_trial,L"气流实验",false,enabled);
#else
        button({15,h-376,left-30,31},airport_trial,L"东屿机场编辑器    ›",false,enabled);
#endif
        button({15,h-339,left-30,31},assistant,L"AI 开发助手    ›",false,enabled);
        button({15,h-302,left-30,31},flow_toggle,L"可视化节点    ›");
        button({15,h-265,left-30,31},experiment,L"物理实验室    ›",false,enabled);
        button({15,h-228,left-30,31},dam_trial,L"河谷溃坝试验    ›",false,enabled);
        button({15,h-191,left-30,31},iso_trial,L"核物理实验    ›",false,enabled);
        text(dc,{18,top+4,165,40},L"场景层级",bright,2);
        const auto& package=doc.package();
        text(dc,{left-52,top+4,32,40},std::to_wstring(package.scene.objects.size()),muted,4,DT_RIGHT);
        fill(dc,{0,top+46,left,1},edge);
        text(dc,{19,top+48,left-25,42},L"▾   山谷断桥",bright,1);
        int y=top+90;
        int row=0;
        for(auto& o:package.scene.objects){
            Box b{9,y,left-18,38};
            if(y+38>=h-379) break;
            add(b,select+row);
            bool mark=doc.selected().id==o.id;
            if(mark || hover==select+row) fill(dc,b,mark?active:edge,7);
            if(mark) fill(dc,{10,y+9,3,20},mint);
            fill(dc,{31,y+14,10,10},rgb(package.asset(o.asset).color),4);
            auto name=o.kind==Kind::pier?(o.id==500?L"西岸桥墩":L"东岸桥墩"):kind(o.kind);
            text(dc,{52,y,110,38},name,mark?mint:bright);
            text(dc,{left-61,y,39,38},std::to_wstring(o.id),muted,4,DT_RIGHT);
            y+=40; ++row;
        }
        fill(dc,{17,h-152,left-34,1},edge);
        text(dc,{18,h-145,left-30,34},L"世界状态",bright,1);
        button({106,h-146,left-121,29},terrain_trial,L"地形试走",false,enabled);
        auto* runtime=doc.runtime();
        text(dc,{18,h-109,94,26},L"桥梁通行",muted,0);
        text(dc,{104,h-109,100,26},runtime && runtime->damaged()?L"已封路":L"正常",runtime && runtime->damaged()?gold:mint,0,DT_RIGHT);
        text(dc,{18,h-80,94,26},L"物理步号",muted,0);
        text(dc,{92,h-80,112,26},std::to_wstring(runtime?runtime->step():0),bright,4,DT_RIGHT);
        if(rx-left>732) text(dc,{left+16,top,120,bar},frame.preview?L"材质球   /   PBR":L"透视视口    /    3D",muted,0);
        button({rx-497,top+6,78,28},performance,L"GPU 计时",profiling);
        button({rx-411,top+6,91,28},material,frame.preview?L"返回场景":L"材质预览",frame.preview!=0,enabled);
        button({rx-312,top+6,78,28},look,frame.light==render::Frame::Light::day?L"日间":frame.light==render::Frame::Light::wet?L"雨后":L"逆光");
        button({rx-226,top+6,64,28},collision,L"碰撞",frame.collision);
        button({rx-154,top+6,64,28},shadows,L"阴影",frame.shadows);
        button({rx-82,top+6,68,28},reset,L"复位");
        text(dc,{rx+18,top+4,130,40},L"属性检查器",bright,2);
        button({w-92,top+10,74,27},focus,L"定位");
        fill(dc,{rx,top+46,right,1},edge);
        auto o=doc.selected();
        text(dc,{rx+18,top+52,right-26,36},wide(o.name),bright,2);
        text(dc,{rx+18,top+87,right-26,23},std::format(L"{}     /     ID {}     /     v2",kind(o.kind),o.id),muted,0);
        auto section=[&](int sy,std::wstring_view label){
            fill(dc,{rx+1,sy,right-1,34},edge);
            text(dc,{rx+17,sy,right-26,34},label,bright,1);
        };
        auto number_field=[&](Box b,int index,std::wstring_view name){
            int id=property+index;
            auto values=package.asset(o.asset).surface;
            double val=index==12?values.roughness:index==13?values.metallic:field(o,index);
            if(enabled) add(b,id);
            fields.push_back({b,std::wstring(name),val,index});
            fill(dc,b,enabled && id==hover?active:outer,6);
            text(dc,{b.x+6,b.y,16,b.h},name,index%3==0?rgb(0xf2948d):index%3==1?mint:blue,4);
            text(dc,{b.x+17,b.y,b.w-25,b.h},std::format(L"{:.5g}",val),enabled?bright:muted,4,DT_RIGHT);
        };
        auto triple=[&](int sy,int index,std::wstring_view name){
            text(dc,{rx+18,sy,right-30,29},name,muted,0);
            for(int i=0;i<3;++i) number_field({rx+17+i*91,sy+30,85,32},index+i,i==0?L"X":i==1?L"Y":L"Z");
        };
        auto scalar=[&](int sy,int index,std::wstring_view name){
            text(dc,{rx+18,sy,142,32},name,muted,0);
            number_field({rx+160,sy,124,32},index,L"");
        };
        if(frame.preview){
            auto& a=package.asset(o.asset);
            section(top+128,L"物理材质    /    PBR");
            fill(dc,{rx+18,top+182,50,50},rgb(a.color),10);
            text(dc,{rx+80,top+180,198,25},wide(a.name),bright,1);
            text(dc,{rx+80,top+205,198,25},std::format(L"sRGB    #{:06X}",a.color),muted,4);
            scalar(top+261,12,L"粗糙度   0.08 – 1");
            scalar(top+308,13,L"金属度   0 – 1");
            section(top+373,L"引用此材质的对象");
            int start=top+418;
            for(auto& item:package.scene.objects) if(item.asset==o.asset){
                text(dc,{rx+19,start,254,29},std::to_wstring(item.id)+L"     "+wide(item.name),bright,1);
                start+=34;
            }
            text(dc,{rx+19,start+28,256,29},L"修改会同步至所有引用对象",gold,0);
        }else{
        section(top+128,L"变换");
        triple(top+170,0,L"位置  /  m");
        triple(top+242,3,L"尺寸  /  m");
        scalar(top+319,6,L"绕 Y 轴旋转  /  rad");
        int sy=top+371;
        if(o.kind==Kind::bridge){
            section(sy,L"可断裂连接");
            scalar(sy+49,11,L"冲量阈值  /  N·s");
            text(dc,{rx+18,sy+92,right-34,30},std::format(L"最大冲量    {:.1f} N·s",runtime?runtime->state().peak_impulse:0.),gold,0);
            sy+=138;
        }else if(o.kind==Kind::boulder){
            section(sy,L"球形刚体");
            scalar(sy+48,10,L"质量  /  kg");
            triple(sy+92,7,L"初速度  /  m/s");sy+=170;
        }
        if(sy+92<h-30){
            section(sy,L"资产引用");
            auto& a=package.asset(o.asset);
            fill(dc,{rx+18,sy+50,26,26},rgb(a.color),8);
            text(dc,{rx+54,sy+44,right-66,36},wide(a.name),bright,1);
            if(o.target) text(dc,{rx+18,sy+81,right-34,25},L"关联对象     #"+std::to_wstring(o.target),muted,0);
        }
        }
        int ay=h-bottom+1;
        if(profiling){
            text(dc,{left+15,ay+2,170,32},L"GPU 任务计时",bright,1);
            text(dc,{left+153,ay+2,rx-left-170,32},std::format(L"Targets {} MiB    /    Local {} MiB    /    Budget {} MiB",
                perf.target_bytes>>20,perf.local_usage>>20,perf.budget>>20),muted,4,DT_RIGHT);
            int ix=left+16;
            int space=(rx-left-30)/int(std::max(size_t(1),perf.timings.size()));
            double peak=.001;
            for(auto& t:perf.timings) peak=std::max(peak,t.gpu_ms);
            for(auto& t:perf.timings){
                text(dc,{ix,ay+37,space-5,26},wide(t.pass),bright,4);
                fill(dc,{ix,ay+67,space-9,5},edge);
                fill(dc,{ix,ay+67,std::max(1,int((space-9)*t.gpu_ms/peak)),5},mint);
                text(dc,{ix,ay+79,space-4,26},std::format(L"{:.3f} ms",t.gpu_ms),muted,4);
                ix+=space;
            }
        }else{
        text(dc,{left+16,ay+3,240,34},L"资产浏览器",bright,1);
        text(dc,{left+147,ay+4,310,32},L"Content   /   ValleyBridge",muted,4);
        int ax=left+16;
        int aw=std::min(175,(rx-left-32)/int(package.assets.size()));
        for(auto& a:package.assets){
            Box b{ax,ay+41,aw-7,70};
            fill(dc,b,a.id==o.asset?active:dark,7);
            fill(dc,{ax+11,ay+52,25,23},rgb(a.color),5);
            text(dc,{ax+44,ay+49,aw-55,27},L"#"+std::to_wstring(a.id),muted,4);
            text(dc,{ax+11,ay+76,aw-21,29},wide(a.name),a.id==o.asset?mint:bright,0);
            for(int k=0;k<int(package.scene.objects.size());++k) if(package.scene.objects[k].asset==a.id){
                add(b,select+k);break;
            }
            ax+=aw;
        }
        }
        fill(dc,{0,h-29,w,29},dark);
        text(dc,{16,h-29,w/2-22,29},note,mint,0);
        auto rate=fps?std::to_wstring(fps)+L" FPS":std::wstring(L"Frame 0");
        text(dc,{w/2,h-29,w/2-18,29},std::format(L"{}   /   DX12   /   {}   ·   {} x {}",adapter,rate,viewport().w,viewport().h),muted,4,DT_RIGHT);
    }
    int hit(int x,int y) const{
        for(auto& a:hits) if(a.box.has(x,y)) return a.action;
        return none;
    }
    void finish(bool accept){
        if(!editing) return;
        auto index=*editing;editing.reset();
        wchar_t buf[100]{};
        GetWindowTextW(edit,buf,100);
        ShowWindow(edit,SW_HIDE);
        if(accept){
            try{
                wchar_t* end=nullptr;
                double v=std::wcstod(buf,&end);
                if(end==buf || *end || !std::isfinite(v)) throw std::invalid_argument("invalid number");
                auto r=doc.selected();
                if(index==30 || index==31){
                    auto graph=doc.package().flow;
                    auto& n=graph.node(selected_node);
                    if(index==30){
                        if(v<0 || v>3 || std::floor(v)!=v) throw std::invalid_argument("expected variable slot 0..3");
                        n.slot=unsigned(v);
                    }else n.value=v;
                    doc.change_flow(std::move(graph));dry_run.reset();note=L"节点属性已提交";
                }else if(index==12 || index==13){
                    auto values=doc.package().asset(r.asset).surface;
                    if(index==12) values.roughness=v;else values.metallic=v;
                    doc.change_surface(values);note=L"已更新共享材质";
                }else if(field(r,index)!=v){
                    field(r,index)=v;
                    if(r.kind==Kind::boulder && index>=3 && index<=5) r.transform.size={v,v,v};
                    doc.change(r);
                    note=L"属性已提交    ·    Ctrl+Z 撤销";
                }
            }catch(const std::exception& e){note=L"未提交    ·    "+wide(e.what());}
        }
        redraw();
    }
    void act(int action){
        finish(true);
        if(graph_open&&(action==num_toggle||numeric_open)){
            if(action==flow_toggle)action=num_toggle;
            numeric_action(action);redraw();return;
        }
        if(action==assistant || ai_open){assistant_action(action);redraw();return;}
        if(isotope_action(action) || flood_action(action)){redraw();return;}
        if(action==terrain_trial||action==airport_trial||action==gas_trial||action==volume_trial){
            const bool gas=action==gas_trial||action==volume_trial;
            const bool field=action==airport_trial;
            const auto dir=platform::executable_directory();
            const auto app=dir/((field||gas)?"MAJOTOEditor.exe":"MAJOTOTerrain.exe");
            auto command=L"\""+app.wstring()+L"\""+(action==volume_trial?L" --volume-lab":gas?L" --gas-lab":field?L" --airport":hidden?L" --tour-check":L"");
            STARTUPINFOW start{};start.cb=sizeof(start);
            PROCESS_INFORMATION process{};
            if(!CreateProcessW(app.c_str(),command.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,
                               nullptr,dir.c_str(),&start,&process))
                throw std::runtime_error("cannot start editor tool");
            CloseHandle(process.hThread);
            if(hidden){
                DWORD code=1;
                terrain_verified=WaitForSingleObject(process.hProcess,60000)==WAIT_OBJECT_0&&
                    GetExitCodeProcess(process.hProcess,&code)&&code==0;
            }
            CloseHandle(process.hProcess);
            note=gas?L"已打开可压缩气流实验":field?L"已打开东屿机场编辑器":L"已打开独立河谷地形试走窗口";redraw();return;
        }
        if(action==flow_toggle){
            graph_open=!graph_open;link_from=0;
            ShowWindow(static_cast<HWND>(view->surface().handle),graph_open?SW_HIDE:SW_SHOWNA);
            note=graph_open?L"连接输出和输入端口，预演事件或实际试玩":L"已返回场景";
            redraw();return;
        }
        if(graph_open && action>=node_card){graph_action(action);redraw();return;}
        if(graph_open && (action==undo || action==redo || action==play || action==stop)){link_from=0;dry_run.reset();}
        auto lab_camera=[&](){
            double aspect=double(viewport().w)/viewport().h;
            frame.camera={{0,2.1,.2},.19,.32,std::max(15.45,26./aspect),.68};
        };
        if(action==experiment && !lab && doc.mode()==Mode::edit){
            prior=frame.camera;
            auto standard=assets::load_async(platform::executable_directory()/"Content/ValleyBridge.gpk").get();
            lab.emplace(standard.scene);remainder=0;lab_camera();
            note=L"固定基准试件    ·    场景文档已保留";
            redraw();return;
        }
        if(lab){
            auto& s=lab->state();
            if(action==experiment){lab.reset();frame.camera=prior;note=L"已返回场景";}
            else if(action==quality){
                auto target=s.mode==physics::Mode::realtime?physics::Mode::precision:physics::Mode::realtime;
                note=lab->change(target)?L"转换成功    ·    步号、事件与总水量保持连续":L"转换被拒绝    ·    原模式已保留";
            }else if(action==single && lab->paused() && s.tick<240){
                lab->pause(false);lab->advance();lab->pause(true);note=L"已推进一个提交步";
            }else if(action==play || action==stop){
                if(action==stop || s.tick>=240){
                    auto mode=s.mode;
                    auto standard=assets::load_async(platform::executable_directory()/"Content/ValleyBridge.gpk").get();
                    lab.emplace(standard.scene,mode);remainder=0;
                }
                if(action==play) lab->pause(!lab->paused());
                note=lab->paused()?L"暂停    ·    可切换精度":L"实验运行中";
            }else if(action==shadows) frame.shadows=!frame.shadows;
            else if(action==reset) lab_camera();
            redraw();return;
        }
        if(action>=property){
            for(auto& f:fields) if(f.index==action-property){
                auto b=f.box;
                editing=f.index;
                SetWindowTextW(edit,std::format(L"{:.12g}",f.value).c_str());
                SetWindowPos(edit,HWND_TOP,b.x,b.y,b.w,b.h,SWP_SHOWWINDOW);
                SetFocus(edit);SendMessageW(edit,EM_SETSEL,0,-1);
                break;
            }
        }else if(action>=select){
            doc.select(doc.package().scene.objects.at(action-select).id);
            note=L"已选中    ·    "+wide(doc.selected().name);
        }else switch(action){
            case performance: profiling=!profiling;break;
            case material:
                if(frame.preview){frame.camera=prior_scene;frame.preview=0;}
                else {prior_scene=frame.camera;frame.preview=doc.selected().asset;frame.camera={{0,.96,0},.45,.29,4.7,.62};}
                break;
            case look:
                if(doc.mode()==Mode::edit) doc.lighting((doc.package().light+1)%3);
                else frame.light=render::Frame::Light((int(frame.light)+1)%3);
                break;
            case save:
                fs::create_directories(source.parent_path());
                doc.save(source);note=L"已保存    ·    "+source.wstring(); break;
            case publish:
                fs::create_directories(output.parent_path());
                doc.publish(output);note=L"已打包    ·    "+output.wstring();break;
            case undo: doc.undo();note=L"已撤销";break;
            case redo: doc.redo();note=L"已重做";break;
            case play:
                if(frame.preview){frame.camera=prior_scene;frame.preview=0;}
                doc.play_pause();
                note=doc.mode()==Mode::paused?L"已暂停    ·    继续或重置试玩":L"独立试玩中    ·    属性只读";
                break;
            case stop: doc.reset();note=L"已退出试玩，场景文档保持原样";break;
            case collision: frame.collision=!frame.collision;break;
            case shadows: frame.shadows=!frame.shadows;break;
            case reset: frame.camera=frame.preview?render::Camera{{0,.96,0},.45,.29,4.7,.62}:render::Camera{};break;
            case focus:{
                if(frame.preview){frame.camera={{0,.96,0},.45,.29,4.7,.62};break;}
                auto& t=doc.selected().transform;
                frame.camera.target=t.position;
                frame.camera.radius=std::clamp(1.6*math::length(t.size),4.,55.);
                break;
            }
        }
        redraw();
    }
    void action(int id){
        try{act(id);}catch(const std::exception& e){note=L"操作失败    ·    "+wide(e.what());redraw();}
    }
    static LRESULT CALLBACK input(HWND handle,UINT msg,WPARAM w,LPARAM l){
        auto* app=reinterpret_cast<Studio*>(GetWindowLongPtrW(handle,GWLP_USERDATA));
        if(msg==WM_KEYDOWN && (w==VK_RETURN || w==VK_ESCAPE)){
            app->finish(w==VK_RETURN);
            SetFocus(app->parent);
            return 0;
        }
        if(msg==WM_KILLFOCUS) app->finish(true);
        return CallWindowProcW(app->original,handle,msg,w,l);
    }
    static LRESULT CALLBACK route(HWND handle,UINT msg,WPARAM wp,LPARAM lp){
        if(msg==WM_NCCREATE){
            auto* data=reinterpret_cast<CREATESTRUCTW*>(lp);
            auto* s=static_cast<Studio*>(data->lpCreateParams);
            s->parent=handle;
            SetWindowLongPtrW(handle,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(s));
        }
        auto* s=reinterpret_cast<Studio*>(GetWindowLongPtrW(handle,GWLP_USERDATA));
        if(!s) return DefWindowProcW(handle,msg,wp,lp);
        try{
            switch(msg){
            case WM_CLOSE: s->closing=true;return 0;
            case WM_ERASEBKGND:return 1;
            case WM_GETMINMAXINFO: reinterpret_cast<MINMAXINFO*>(lp)->ptMinTrackSize={1080,775};return 0;
            case WM_SIZE:
                if(wp!=SIZE_MINIMIZED){
                    s->finish(true);
                    s->w=LOWORD(lp);s->h=HIWORD(lp);s->layout();s->redraw();
                }
                return 0;
            case WM_PAINT:{
                PAINTSTRUCT ps{};
                auto dst=BeginPaint(handle,&ps);
                Bitmap b(s->w,s->h);
                s->draw(b.dc);
                BitBlt(dst,0,0,s->w,s->h,b.dc,0,0,SRCCOPY);
                EndPaint(handle,&ps);return 0;
            }
            case WM_MOUSEMOVE:{
                if(s->graph_open && s->drag_index>=0){
                    s->move_node(GET_X_LPARAM(lp),GET_Y_LPARAM(lp));return 0;
                }
                int current=s->hit(GET_X_LPARAM(lp),GET_Y_LPARAM(lp));
                if(current!=s->hover){s->hover=current;s->redraw();}
                if(current) SetCursor(LoadCursorW(nullptr,current>=property && current<node_card?IDC_IBEAM:IDC_HAND));
                return 0;
            }
            case WM_LBUTTONDOWN:{
                auto id=s->hit(GET_X_LPARAM(lp),GET_Y_LPARAM(lp));
                SetFocus(handle);s->action(id);
                if(s->graph_open && id>=node_card && id<inlet && s->doc.mode()==Mode::edit){
                    s->drag_index=id-node_card;s->dragged=s->doc.package().flow.nodes.at(s->drag_index);
                    auto b=s->card(s->dragged);
                    s->grab_x=GET_X_LPARAM(lp)-b.x;s->grab_y=GET_Y_LPARAM(lp)-b.y;
                    SetCapture(handle);
                }
                return 0;
            }
            case WM_LBUTTONUP: s->drop_node();return 0;
            case WM_CAPTURECHANGED: s->drag_index=-1;return 0;
            case WM_RBUTTONDOWN:
                if(s->graph_open) s->disconnect(s->hit(GET_X_LPARAM(lp),GET_Y_LPARAM(lp)));
                return 0;
            case WM_KEYDOWN:
                if(GetKeyState(VK_CONTROL)&0x8000){
                    if(wp=='Z') s->action(undo);
                    if(wp=='Y') s->action(redo);
                    if(wp=='S') s->action(save);
                }else if(wp==VK_SPACE) s->action(play);
                else if(wp==VK_ESCAPE) s->closing=true;
                else if(wp=='F') s->action(focus);
                return 0;
            }
        }catch(const std::exception& e){s->note=wide(e.what());s->redraw();return 0;}
        return DefWindowProcW(handle,msg,wp,lp);
    }
    void create(){
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        WNDCLASSW wc{};
        wc.lpfnWndProc=route;wc.lpszClassName=L"GameEngine.Studio";
        wc.hInstance=GetModuleHandleW(nullptr);wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
        if(!RegisterClassW(&wc) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS) throw std::runtime_error("register Studio");
        DWORD style=(hidden?WS_POPUP:WS_OVERLAPPEDWINDOW)|WS_CLIPCHILDREN;
        RECT box{0,0,w,h};AdjustWindowRectExForDpi(&box,style,FALSE,0,GetDpiForSystem());
        if(!CreateWindowExW(0,wc.lpszClassName,L"MAJOTO   /   山谷断桥 · 场景编辑器",style,CW_USEDEFAULT,CW_USEDEFAULT,
           box.right-box.left,box.bottom-box.top,nullptr,nullptr,wc.hInstance,this)) throw std::runtime_error("create Studio");
        edit=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|ES_AUTOHSCROLL|ES_RIGHT|WS_BORDER,
            0,0,1,1,parent,nullptr,wc.hInstance,nullptr);
        if(!edit) throw std::runtime_error("create property field");
        SendMessageW(edit,WM_SETFONT,reinterpret_cast<WPARAM>(fonts[1]),FALSE);
        SendMessageW(edit,EM_SETLIMITTEXT,80,0);
        SetWindowLongPtrW(edit,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(this));
        original=reinterpret_cast<WNDPROC>(SetWindowLongPtrW(edit,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(input)));
    }
    rhi::Image render_scene(render::Viewport& viewport,double dt){
        if(isotope) return render_isotopes(viewport,dt);
        if(flood) return render_flood(viewport,dt);
        if(doc.mode()==Mode::edit) frame.light=render::Frame::Light(doc.package().light);
        if(material_revision!=doc.package().scene.revision){
            viewport.update_materials(doc.package());material_revision=doc.package().scene.revision;
        }
        if(frame.preview) frame.preview=doc.selected().asset;
        if(lab){
            if(!lab->paused()){
                remainder+=dt*120;
                while(remainder>=1 && lab->state().tick<240){lab->advance();remainder-=1;}
                if(lab->state().tick>=240){lab->pause(true);note=L"实验完成    ·    可重新运行";}
            }
            frame.width=view->surface().width;frame.height=view->surface().height;
            frame.capture=hidden;frame.vsync=!hidden;
            auto physical=frame;
            physical.preview=0;
            return viewport.lab(lab->state(),physical);
        }
        doc.update(dt);
        auto rt=doc.runtime();
        frame.time=rt?rt->clock()*world::Valley::delta:0;
        frame.broken=rt && rt->damaged();
        frame.road_closed=rt && rt->route_closed();
        frame.roll=rt?(doc.package().scene.get(rt->state().rock_id).transform.position.x-rt->state().rock.p.x)/rt->state().radius:0;
        auto surface=view->surface();
        frame.width=surface.width;frame.height=surface.height;
        frame.capture=hidden;frame.vsync=!hidden;
        return viewport.render(doc.snapshot(),frame);
    }
    void exercise(render::Viewport& renderer,rhi::Device& device,const fs::path& evidence){
        fs::create_directories(evidence);
        Bitmap b(w,h);
        draw(b.dc);
        auto ui=b.image();
        auto image=render_scene(renderer,0);
        Box area=viewport();
        GE_REQUIRE(image.width==unsigned(area.w) && image.height==unsigned(area.h));
        for(int y=0;y<area.h;++y)
            std::copy_n(image.rgba.begin()+size_t(y)*area.w*4,area.w*4,ui.rgba.begin()+4*(size_t(y+area.y)*w+area.x));
        platform::write_png(evidence/"studio.png",w,h,ui.rgba);
        auto click=[&](int action){
            draw(b.dc);
            auto it=std::ranges::find(hits,action,&Hit::action);
            GE_REQUIRE(it!=hits.end());
            auto r=it->box;
            SendMessageW(parent,WM_LBUTTONDOWN,0,MAKELPARAM(r.x+r.w/2,r.y+r.h/2));
            SendMessageW(parent,WM_LBUTTONUP,0,MAKELPARAM(r.x+r.w/2,r.y+r.h/2));
        };
        auto number=[&](int index,const wchar_t* value){
            click(property+index);
            GE_REQUIRE(editing==index);
            SetWindowTextW(edit,value);SendMessageW(edit,WM_KEYDOWN,VK_RETURN,0);
        };
        click(terrain_trial);
        GE_REQUIRE(terrain_verified);
        std::cout<<"Terrain UI PASS / isolated 3D walk and tile replay\n";
        click(select+4);number(0,L"-3.75");
        GE_REQUIRE(doc.selected().id==500 && doc.selected().transform.position.x==-3.75);
        click(select+1);number(11,L"18000");
        GE_REQUIRE(doc.selected().body.strength==18000.);
        click(undo);GE_REQUIRE(doc.selected().body.strength==8500);
        click(redo);
        click(dam_trial);
        GE_REQUIRE(flood && flood->strength()==18000.);
        click(dam_trial);
        click(save);click(publish);
        GE_REQUIRE(!doc.dirty() && serialize(assets::load_async(output).get())==serialize(doc.package()));
        click(play);auto initial=render_scene(renderer,0);
        platform::write_png(evidence/"preview.png",initial.width,initial.height,initial.rgba);
        render_scene(renderer,.7);
        click(play);GE_REQUIRE(doc.mode()==Mode::paused && !doc.runtime()->damaged());
        click(stop);click(undo);click(play);render_scene(renderer,.7);
        GE_REQUIRE(doc.runtime()->damaged());
        click(stop);GE_REQUIRE(!doc.runtime() && doc.selected().body.strength==8500);
        click(material);
        number(12,L"0.21");number(13,L"0.87");
        GE_REQUIRE(doc.package().asset(12).surface.metallic==.87);
        auto ball=render_scene(renderer,0);
        perf=device.last_profile();click(performance);
        draw(b.dc);
        auto material_ui=b.image();
        for(int y=0;y<area.h;++y)
            std::copy_n(ball.rgba.begin()+size_t(y)*area.w*4,area.w*4,material_ui.rgba.begin()+4*(size_t(y+area.y)*w+area.x));
        platform::write_png(evidence/"material-ui.png",w,h,material_ui.rgba);
        click(undo);click(undo);click(material);click(performance);
        GE_REQUIRE(!frame.preview && doc.package().asset(12).surface.metallic==0);
        auto text=serialize(doc.package());
        click(experiment);click(play);render_scene(renderer,.5);
        click(play);GE_REQUIRE(lab->paused() && lab->state().tick==60);
        click(quality);click(single);
        GE_REQUIRE(lab->state().mode==physics::Mode::precision && lab->state().tick==61);
        auto image2=render_scene(renderer,0);
        draw(b.dc);auto labui=b.image();
        for(int y=0;y<area.h;++y)
            std::copy_n(image2.rgba.begin()+size_t(y)*area.w*4,area.w*4,labui.rgba.begin()+4*(size_t(y+area.y)*w+area.x));
        platform::write_png(evidence/"lab-ui.png",w,h,labui.rgba);
        click(play);render_scene(renderer,.2);click(play);click(quality);
        GE_REQUIRE(lab->state().mode==physics::Mode::realtime && lab->state().events==1);
        click(experiment);GE_REQUIRE(!lab && text==serialize(doc.package()));
        const auto before_flood=frame.camera;
        const auto selected_before=doc.selected().id;
        const auto dirty_before=doc.dirty();
        const auto undo_before=doc.can_undo(),redo_before=doc.can_redo();
        click(dam_trial);
        GE_REQUIRE(flood && flood->paused() && flood->strength()==8500);
        click(dam_divert);
        GE_REQUIRE(flood->state().diverted);
        click(play);
        draw(b.dc);
        for(int id:{quality,single,dam_divert,dam_save,dam_load}) GE_REQUIRE(std::ranges::find(hits,id,&Hit::action)==hits.end());
        render_scene(renderer,.5);
        click(play);
        GE_REQUIRE(flood->paused() && flood->state().tick==60);
        click(quality);click(single);
        GE_REQUIRE(flood->mode()==physics::Mode::precision && flood->state().tick==61 && flood->check().valid());
        click(quality);click(stop);
        GE_REQUIRE(flood->mode()==physics::Mode::realtime && flood->state().tick==0 && flood->state().diverted);
        click(dam_divert);click(reset);
        GE_REQUIRE(!flood->state().diverted && flood->state().tick==0);
        click(play);
        const auto flood_view=render_scene(renderer,5.);
        click(play);
        const auto& flood_state=flood->state();
        GE_REQUIRE(flood->paused() && flood_state.tick==600 && flood_state.breach && flood_state.arrival &&
            flood_state.fracture && flood_state.events==1 && flood_state.road && flood->alarms()==1 &&
            !flood_state.diverted && flood->check().valid());
        GE_REQUIRE(flood_view.width==unsigned(area.w) && flood_view.height==unsigned(area.h));
        platform::write_png(evidence/"flood-preview.png",flood_view.width,flood_view.height,flood_view.rgba);
        draw(b.dc);
        auto flood_ui=b.image();
        for(int y=0;y<area.h;++y)
            std::copy_n(flood_view.rgba.begin()+size_t(y)*area.w*4,area.w*4,
                flood_ui.rgba.begin()+4*(size_t(y+area.y)*w+area.x));
        platform::write_png(evidence/"flood-ui.png",w,h,flood_ui.rgba);
        doc.publish(evidence/"flood.gpk");
        GE_REQUIRE(serialize(assets::load_async(evidence/"flood.gpk").get())==text);
        const auto saved_flood=flood_state;
        click(dam_save);
        GE_REQUIRE(fs::exists(source.parent_path()/"dam-trial.fld"));
        click(stop);
        GE_REQUIRE(flood->state().tick==0 && flood->state().debris.empty() && !flood->state().road);
        click(dam_load);
        GE_REQUIRE(flood->paused() && flood->mode()==physics::Mode::realtime && flood->state()==saved_flood &&
            flood->state().tick==600 && flood->state().road && flood->state().debris.size()==16 && flood->alarms()==0);
        click(single);
        GE_REQUIRE(flood->state().tick==601 && flood->state().events==1 && flood->alarms()==0 && flood->check().valid());
        {
            const int width=w,height=h;
            w=1064;h=736;
            Bitmap compact(w,h);
            draw(compact.dc);
            for(int id:{dam_trial,quality,single,play,stop,dam_divert,reset,dam_save,dam_load}){
                const auto hit=std::ranges::find(hits,id,&Hit::action);
                GE_REQUIRE(hit!=hits.end() && hit->box.x>=0 && hit->box.x+hit->box.w<=w &&
                    hit->box.y>=0 && hit->box.y+hit->box.h<=h);
            }
            w=width;h=height;
        }
        click(dam_trial);
        GE_REQUIRE(!flood && doc.mode()==Mode::edit && !doc.runtime() && text==serialize(doc.package()) &&
            selected_before==doc.selected().id && dirty_before==doc.dirty() &&
            undo_before==doc.can_undo() && redo_before==doc.can_redo() &&
            before_flood.position()==frame.camera.position() && before_flood.fov==frame.camera.fov);
        std::cout<<"Flood UI PASS / side channel / pause / precision / single step / reset / bridge fracture and local alarm / save and restore / authoring restored\n";
        click(iso_trial);
        GE_REQUIRE(isotope && isotope->paused() && isotope->state().tick==0 &&
            isotope_bench==world::Bench::detector);
        click(play);
        draw(b.dc);
        for(int id:{quality,single,iso_fast,iso_distance_up,iso_save,iso_load,iso_catch})
            GE_REQUIRE(std::ranges::find(hits,id,&Hit::action)==hits.end());
        render_scene(renderer,.5);click(play);
        GE_REQUIRE(isotope->paused() && isotope->state().tick==60);
        click(single);
        GE_REQUIRE(isotope->state().tick==61);
        click(stop);click(quality);
        click(iso_distance_up);click(iso_distance_up);click(iso_shield);click(iso_fast);
        const auto isotope_reference=isotope->state();
        GE_REQUIRE(isotope->paused() && isotope_reference.tick==8*world::IsotopeLab::hz &&
            isotope_reference.mode==physics::Mode::precision && std::abs(isotope_reference.material.parent-2048.)<1.e-9 &&
            isotope_reference.events==1 && isotope_reference.settings.distance==6. && isotope_reference.settings.shield);
        auto isotope_image=[&](const char* name,bool preview=false){
            const auto image=render_scene(renderer,0);
            GE_REQUIRE(image.width==unsigned(area.w) && image.height==unsigned(area.h));
            if(preview) platform::write_png(evidence/"isotope-preview.png",image.width,image.height,image.rgba);
            draw(b.dc);
            auto combined=b.image();
            for(int y=0;y<area.h;++y)
                std::copy_n(image.rgba.begin()+size_t(y)*area.w*4,area.w*4,
                    combined.rgba.begin()+4*(size_t(y+area.y)*w+area.x));
            platform::write_png(evidence/name,w,h,combined.rgba);
        };
        isotope_image("isotope-ui.png",true);
        click(iso_generator);
        GE_REQUIRE(isotope_bench==world::Bench::generator && isotope->state()==isotope_reference);
        isotope_image("generator-ui.png");
        click(iso_micro);
        const auto samples=isotope->counts();
        GE_REQUIRE(isotope_bench==world::Bench::micro && isotope->state()==isotope_reference &&
            samples.parent+samples.daughter+samples.stable==world::IsotopeLab::size);
        isotope_image("micro-ui.png");
        click(quality);
        GE_REQUIRE(isotope->state().mode==physics::Mode::realtime && isotope->state().energy==isotope_reference.energy);
        click(quality);
        GE_REQUIRE(isotope->state()==isotope_reference);
        click(iso_save);
        click(iso_generator);click(iso_online);
        GE_REQUIRE(!isotope->state().settings.online && isotope->output().power>0 && isotope->output().afterheat>0);
        click(iso_cooling);
        GE_REQUIRE(!isotope->state().settings.online && !isotope->state().settings.cooling && isotope->output().power==0);
        if(isotope->state().policy.offline) click(iso_policy);
        click(iso_catch);
        GE_REQUIRE(isotope->state().tick==isotope_reference.tick);
        click(iso_policy);click(iso_catch);
        GE_REQUIRE(isotope->state().tick==isotope_reference.tick+8*world::IsotopeLab::hz);
        const auto caught_up=isotope->state();
        click(iso_catch);
        GE_REQUIRE(isotope->state()==caught_up);
        click(stop);click(iso_load);
        GE_REQUIRE(isotope->paused() && isotope->state()==isotope_reference && isotope->alerts()==0);
        {
            using Lab=world::IsotopeLab;
            auto near_limit=Lab::limit-1;
            isotope->catch_up(near_limit,true);
            click(iso_fast);
            GE_REQUIRE(isotope->paused() && isotope->state().clock==Lab::limit);
            draw(b.dc);
            for(int id:{play,single,iso_fast}) GE_REQUIRE(std::ranges::find(hits,id,&Hit::action)==hits.end());
            click(iso_load);
            isotope->catch_up(near_limit,true);
            click(single);
            GE_REQUIRE(isotope->paused() && isotope->state().clock==Lab::limit);
            click(iso_load);
            isotope->catch_up(near_limit,true);
            click(play);render_scene(renderer,.1);
            GE_REQUIRE(isotope->paused() && isotope->state().clock==Lab::limit);
            click(iso_load);
        }
        {
            const int width=w,height=h;
            w=1064;h=736;
            Bitmap compact(w,h);
            draw(compact.dc);
            for(int id:{iso_trial,iso_detector,iso_generator,iso_micro,iso_fission,iso_fusion,iso_transport,iso_catch,iso_save,iso_load,play,stop}){
                const auto hit=std::ranges::find(hits,id,&Hit::action);
                GE_REQUIRE(hit!=hits.end() && hit->box.x>=0 && hit->box.x+hit->box.w<=w &&
                    hit->box.y>=0 && hit->box.y+hit->box.h<=h);
            }
            layout();
            for(int id:{iso_detector,iso_generator,iso_micro,iso_fission,iso_fusion,iso_transport}){
                click(id);
                const auto compact_image=render_scene(renderer,0);
                const auto compact_area=viewport();
                GE_REQUIRE(compact_image.width==unsigned(compact_area.w) && compact_image.height==unsigned(compact_area.h));
            }
            w=width;h=height;
            layout();
        }
        click(iso_trial);
        GE_REQUIRE(!isotope && doc.mode()==Mode::edit && !doc.runtime() && text==serialize(doc.package()) &&
            selected_before==doc.selected().id && dirty_before==doc.dirty() &&
            undo_before==doc.can_undo() && redo_before==doc.can_redo() &&
            before_flood.position()==frame.camera.position() && before_flood.fov==frame.camera.fov);
        std::cout<<"Isotope UI PASS / three persistent tabs / physics controls / offline idempotence / save and restore / authoring restored\n";
        click(flow_toggle);click(run_graph);
        GE_REQUIRE(dry_run && dry_run->alarm && dry_run->close);
        draw(b.dc);
        auto canvas=b.image();platform::write_png(evidence/"flow-ui.png",w,h,canvas.rgba);
        click(num_toggle);click(num_run);
        GE_REQUIRE(numeric_open&&numeric.state().tick==360&&std::abs(numeric.read(1).x-6.)<1e-10);
        click(num_store);click(num_fast);click(num_step);click(num_recall);
        GE_REQUIRE(speed==2&&numeric.state().tick==360&&numeric.read(7).x==3&&numeric.read(8).x==2);
        draw(b.dc);auto model_view=b.image();platform::write_png(evidence/"numerics-ui.png",w,h,model_view.rgba);
        click(num_fault);click(num_step);
        GE_REQUIRE(numeric.state().tick==360&&note.find(L"singular")!=std::wstring::npos);
        click(num_fault);click(num_model);click(num_run);
        GE_REQUIRE(numeric.read(1).x<4.&&numeric.read(1).x>3.&&!memo);
        click(num_source);click(num_run);
        GE_REQUIRE(std::abs(numeric.read(2).x-6)<1e-10&&numeric.read(9).x==1);
        click(num_source);click(num_step);
        GE_REQUIRE(numeric.read(10).x==3&&numeric.read(9).x==.75);
        click(num_toggle);GE_REQUIRE(!numeric_open);
        std::cout<<"Numeric UI PASS / solve, share, restore, singular rollback and model switch\n";
        click(yes_port+1);click(inlet+5);click(run_graph);
        GE_REQUIRE(dry_run && dry_run->alarm && !dry_run->close);
        doc.publish(evidence/"alarm-only.gpk");
        click(play);doc.update(.68);click(play);
        GE_REQUIRE(doc.runtime()->damaged() && !doc.runtime()->route_closed() && doc.runtime()->alerts()==1);
        click(stop);
        click(flow_toggle);click(dam_trial);click(play);
        render_scene(renderer,5.);click(play);
        GE_REQUIRE(flood->state().fracture && !flood->state().road && flood->alarms()==1);
        click(dam_trial);click(flow_toggle);
        click(undo);click(node_card+2);number(31,L"15000");click(run_graph);
        GE_REQUIRE(dry_run && !dry_run->close && !dry_run->alarm);click(undo);
        click(flag+1);GE_REQUIRE(doc.package().flow.policy.offline);click(undo);
        click(flow_toggle);GE_REQUIRE(!graph_open && text==serialize(doc.package()));
        click(assistant);click(try_plan);
        GE_REQUIRE(proposed && doc.package().light==2 && !doc.package().bridge_header);
        draw(b.dc);auto approvals=b.image();
        platform::write_png(evidence/"assistant-ui.png",w,h,approvals.rgba);
        click(deny_plan);GE_REQUIRE(!proposed && doc.package().light==2);
        click(undo);GE_REQUIRE(text==serialize(doc.package()));
        click(try_plan);click(accept_plan);GE_REQUIRE(doc.package().bridge_header && doc.selected().body.strength==18000);
        if(!fs::exists(evidence/"BridgePolicy.hpp")) click(export_header);
        auto header=platform::read_file(evidence/"BridgePolicy.hpp");
        GE_REQUIRE(std::string(reinterpret_cast<const char*>(header.data()),header.size())==doc.package().cpp());
        click(disconnect_models);click(assistant);
        doc.publish(evidence/"reinforced.gpk");
        auto steel=render_scene(renderer,0);
        platform::write_png(evidence/"reinforced.png",steel.width,steel.height,steel.rgba);
        click(undo);GE_REQUIRE(!doc.package().bridge_header && doc.package().light==2);
        click(undo);GE_REQUIRE(text==serialize(doc.package()));
        render_scene(renderer,0);
        std::cout<<"Assistant UI PASS / offline rehearsal / reject / approve / export / publish / group undo / separate light undo\n";
        // Exercise the same async handoff with an in-process fixture. No endpoint is contacted.
        ai::Service scene_test{"https://test.invalid/scene","scene-stub"};
        ai::Service code_test{"https://test.invalid/code","code-stub",ai::Protocol::text};
        router.route(ai::Task::scene,scene_test);router.route(ai::Task::code,code_test);
        for(auto recipient:{scene_test,code_test}){
            router.grant({ai::project_id(source),recipient,{"Scene","properties"}});
            router.grant({ai::project_id(source),recipient,{"Input","prompt"}});
        }
        router.grant({ai::project_id(source),code_test,{"Code","cpp"}});
        router.grant({ai::project_id(source),code_test,{"Derived","summary"}});
        transport=[](const ai::Service& receiver,std::string_view input){
            GE_REQUIRE(input.find("换桥")!=input.npos);
            return ai::Result{receiver.model=="scene-stub"?"REPLACE":"LIMIT 16500",0};
        };
        click(assistant);
        SetWindowTextW(prompt,L"换桥并调整阈值");
        click(send_request);
        for(int i=0;i<3 && incoming.valid();++i){incoming.wait();poll_model();}
        GE_REQUIRE(proposed && proposed->scene.get(200).body.strength==16500 && !doc.package().bridge_header);
        click(accept_plan);GE_REQUIRE(doc.package().bridge_header && doc.package().light==0);
        click(undo);click(disconnect_models);click(assistant);
        GE_REQUIRE(!ai_open && text==serialize(doc.package()));
        transport=ai::http;
        std::cout<<"Async UI PASS / in-process stub / scene to programming / group preview / approve / undo / disconnect\n";
        std::cout<<"Graph UI PASS / port rewire / preview / threshold / policy / undo\n";
        std::cout<<"Lab UI PASS / step 60 realtime to precision / single step / fracture / realtime / authoring restored\n";
        std::cout<<"Studio controls PASS / moved pier / strength / undo-redo / save / publish / two play sessions / "
                 <<initial.width<<"x"<<initial.height<<'\n';
    }
    int run(const fs::path& evidence){
        create();
        auto b=viewport();
        platform::Window canvas(L"Viewport",b.w,b.h,false);view=&canvas;
        layout();
        auto device=rhi::create_d3d12(canvas.surface(),{hidden,{}});
        adapter=wide(device->stats().adapter);
        render::Viewport renderer(*device,doc.package());
        if(hidden) exercise(renderer,*device,evidence);
        else{
            ShowWindow(parent,GetSystemMetrics(SM_CXSCREEN)<1600 || GetSystemMetrics(SM_CYSCREEN)<980?SW_SHOWMAXIMIZED:SW_SHOW);
            UpdateWindow(parent);
            Stopwatch timer,refresh;
            unsigned frames=0;
            while(open && canvas.poll()){
                if(closing){
                    closing=false;
                    if(!doc.dirty()) break;
                    int selected=MessageBoxW(parent,L"关闭前要保存当前场景吗？",L"MAJOTO",MB_YESNOCANCEL|MB_ICONQUESTION);
                    if(selected==IDNO) break;
                    if(selected==IDYES){
                        if(isotope) action(iso_trial);
                        if(flood) action(dam_trial);
                        action(save);
                        if(!doc.dirty()) break;
                    }
                    timer.reset();
                }
                if(IsIconic(parent) || !canvas.surface().width || !canvas.surface().height){
                    canvas.wait_for_event();timer.reset();continue;
                }
                auto elapsed=std::min(.1,timer.seconds());timer.reset();
                const auto& in=canvas.input();
                if(!editing && !ai_open){
                    if(in.held[VK_CONTROL]){
                        if(in.pressed['S']) action(save);
                        if(in.pressed['Z']) action(undo);
                        if(in.pressed['Y']) action(redo);
                    }else{
                        if(in.pressed[VK_SPACE]) action(play);
                        if(in.pressed['F']) action(focus);
                        if(in.pressed['C']) action(collision);
                        if(in.pressed['H']) action(shadows);
                        if((isotope || flood) && in.pressed['R']) action(reset);
                        else if(isotope) isotope_camera.input(in,elapsed);
                        else if(flood) flood_camera.input(in,elapsed);
                        else frame.camera.input(in,elapsed);
                    }
                }
                const auto previous=doc.runtime()?doc.runtime()->alerts():0;
                if(ai_open){
                    poll_model();
                    std::this_thread::sleep_for(std::chrono::milliseconds(12));
                }else if(graph_open){
                    doc.update(elapsed);
                    std::this_thread::sleep_for(std::chrono::milliseconds(12));
                }else render_scene(renderer,elapsed);
                if(doc.runtime() && doc.runtime()->alerts()>previous) platform::signal_alarm();
                ++frames;
                if(refresh.seconds()>.25){
                    perf=device->last_profile();
                    fps=unsigned(frames/refresh.seconds()+.5);frames=0;refresh.reset();redraw();
                }
            }
        }
        device->idle();device->verify();
        view=nullptr;
        return 0;
    }
};
}
#include "AirportWindow.inl"
int launch_studio(const fs::path& file,const fs::path& evidence,const fs::path& models) try{
    platform::enable_console_utf8();
    auto base=platform::executable_directory();
    auto path=!evidence.empty()?fs::absolute(evidence)/"ValleyBridge.ge":file.empty()?base/"Workspace/ValleyBridge.ge":fs::absolute(file);
    auto data=evidence.empty() && (!file.empty() || fs::exists(path))?
        assets::import_source(path):assets::load_async(base/"Content/ValleyBridge.gpk").get();
    Studio app(std::move(data),path,!evidence.empty());
    if(!models.empty()) app.router=ai::Router::load(models,path);
    if(!evidence.empty()) app.output=fs::absolute(evidence)/"Edited.gpk";
    return app.run(evidence);
}catch(const std::exception& e){log(Level::error,e.what());return 1;}
}
