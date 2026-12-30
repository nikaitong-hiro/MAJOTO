#include "AirPanel.hpp"
#include <windows.h>
#include "Platform/Platform.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>

namespace ge::airport {
fs::path workspace(){
    wchar_t local[32768]{};
    auto count=GetEnvironmentVariableW(L"LOCALAPPDATA",local,32768);
    if(!count||count>=32768)throw std::runtime_error("missing LocalAppData");
    return fs::path(local)/"MAJOTO/Projects/East36.mja";
}
Panel::Panel(fs::path path,bool edit,bool blank):file(std::move(path)),package(file),editable(edit){
    if(blank){
        if(file.extension()==".mja")package.replace_extension(".mjb");
        return;
    }
    if(edit){
        if(file.extension()!=".mja")throw std::invalid_argument("airport project requires .mja");
        package.replace_extension(".mjb");
        if(fs::exists(file))doc.open(read(file,false));
    }else{
        if(file.extension()!=".mjb")throw std::invalid_argument("airport runtime requires .mjb");
        doc.open(read(file,true));paused=false;
    }
}
void Panel::reset(){
    reversed=false;single_=false;meter=Meter{};clock={};
}
void Panel::request(const ai::Transport& transport){
    if(!editable||pending)throw std::logic_error("busy");
    auto ticket=doc.ask(chosen,ai::project_id(file));
    if(!router.inspect(ticket.request).allowed())throw std::logic_error("missing approval");
    auto result=std::async(std::launch::async,[r=router,input=ticket.request,transport]{return r.send(input,transport);});
    pending.emplace(Pending{std::move(ticket),std::move(result)});
    rehearsal=false;status=L"等待已授权模型的建议";
}
void Panel::poll(){
    if(!pending||pending->reply.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return;
    try{
        const auto result=pending->reply.get();
        if(!doc.receive(pending->ticket,result.body))status=L"已忽略过期或无效的建议";
        else{rehearsal=false;status=L"模型建议待确认";}
    }catch(...){status=L"模型连接中断，编辑仍可使用";}
    pending.reset();
}
void Panel::action(Tool a){
    try{apply(a);}catch(const std::exception&){
        status=a==Tool::online?L"无可用模型或数据未授权":L"操作失败，检查文件和参数";
    }
}
void Panel::apply(Tool a){
    if(!editable||a==Tool::none)return;
    if(a!=Tool::load)awaitingReload=false;
    const auto before=doc.revision();
    auto staged=doc.layout();
    auto& r=staged.at(chosen);
    int delta=a==Tool::lower||a==Tool::rangeDown||a==Tool::tiltDown||a==Tool::defaultDown?-1:1;
    bool edit=false;
    switch(a){
    case Tool::westBank:case Tool::eastBank:case Tool::station:case Tool::device:
        chosen=tree.at(size_t(int(a)-int(Tool::westBank)));doc.reject();
        status=L"已选择对象   /   左右键调整";return;
    case Tool::lower:case Tool::raise:
        if(chosen==console)r.value=1-r.value;
        else if(chosen==radar)r.value=std::clamp(r.value+delta,-3,3);
        else r.value=std::clamp((r.value<0?staged.standard:r.value)+delta*5,0,100);
        edit=true;break;
    case Tool::inherit:if(r.parent){r.value=-1;edit=true;}break;
    case Tool::toggle:r.active=!r.active;edit=true;break;
    case Tool::rangeDown:case Tool::rangeUp:
        if(chosen==radar){r.range=std::clamp(delta<0?r.range/2:r.range*2,10,80);edit=true;}break;
    case Tool::tiltDown:case Tool::tiltUp:
        if(chosen==radar){r.tilt=std::clamp(r.tilt+delta,-15,15);edit=true;}break;
    case Tool::defaultDown:case Tool::defaultUp:
        staged.standard=std::clamp(staged.standard+delta*5,0,100);edit=true;break;
    case Tool::undo:status=doc.undo()?L"已撤销":L"没有可撤销的操作";break;
    case Tool::redo:status=doc.redo()?L"已重做":L"没有可重做的操作";break;
    case Tool::save:doc.save(file);status=L"已保存机场源文件   /   MJA";return;
    case Tool::pack:
        store(package,doc.layout(),true);
        if(read(package,true)!=doc.layout())throw std::runtime_error("readback");
        status=L"已生成并校验运行包   /   MJB";return;
    case Tool::load:
        if(doc.dirty()&&!awaitingReload){awaitingReload=true;status=L"有未保存的修改，再按 F9 放弃修改";return;}
        doc.open(read(file,false));awaitingReload=false;status=L"已读取源文件";break;
    case Tool::play:paused=!paused;status=paused?L"模拟暂停":L"模拟运行中";return;
    case Tool::advance:paused=true;single_=true;status=L"单步   /   1 ÷ 120 s";return;
    case Tool::switchPower:
        if(!staged.at(console).active){status=L"开关已停用";return;}
        reversed=!reversed;status=L"测试开关   /   不写入工程";return;
    case Tool::exportLog:{
        auto out=file;out.replace_extension(".timings.csv");
        if(timings.empty()){status=L"请先运行采样";return;}
        std::string csv="object,revision,tick,frame_ns,owed_steps,total_W\n";
        for(auto& p:timings)csv+=std::format("{},{},{},{},{},{}\n",p.id,p.revision,p.step,p.elapsed,p.owed,p.watts);
        if(!out.parent_path().empty())fs::create_directories(out.parent_path());
        platform::replace_file(out,std::as_bytes(std::span(csv.data(),csv.size())));
        status=L"已导出计时记录   /   CSV";return;}
    case Tool::graph:graphVisible=!graphVisible;return;
    case Tool::demo:{
        auto t=doc.ask(chosen,ai::project_id(file));
        auto reply=r.parent?std::format("SET {} {} POWER 1",chosen,r.value==45?80:45):
            std::format("SET {} {}",chosen,chosen==radar?(r.value==2?0:2):1-r.value);
        if(!doc.receive(t,reply))throw std::logic_error("offline example");
        rehearsal=true;status=L"离线演练   /   待确认";return;}
    case Tool::allow:status=doc.accept(true)?L"已合并整组修改":L"建议已失效";break;
    case Tool::deny:doc.reject();status=L"已拒绝整组修改";return;
    case Tool::online:request(ai::http);return;
    case Tool::disconnect:doc.reject();router.disconnect();status=L"已断开模型并撤销授权";return;
    default:return;
    }
    if(edit){doc.commit(staged);status=before==doc.revision()?L"当前值未改变":L"已应用   /   Ctrl Z 撤销";}
    if(before!=doc.revision()){reversed=false;}
}
Tool Panel::hit(double x,double y)const{
    for(auto it=marks.rbegin();it!=marks.rend();++it)
        if(it->action!=Tool::none&&it->x<=x&&x<it->x+it->a&&it->y<=y&&y<it->y+it->b)return it->action;
    return Tool::none;
}
void Panel::input(const platform::Input& raw,unsigned w,unsigned h){
    poll();if(!editable||!w||!h)return;
    const double scale=std::min(w/width,h/height);
    const auto& k=raw.pressed;
    if(k[VK_LBUTTON]){action(hit((raw.x-w*.5)/scale+width*.5,(raw.y-h*.5)/scale+height*.5));return;}
    if(raw.held[VK_CONTROL]&&(k['Z']||k['Y'])){action(k['Z']?Tool::undo:Tool::redo);return;}
    for(auto [key,op]:std::initializer_list<std::pair<int,Tool>>{
        {'1',Tool::westBank},{'2',Tool::eastBank},{'3',Tool::station},{'4',Tool::device},
        {VK_LEFT,Tool::lower},{VK_RIGHT,Tool::raise},{VK_UP,Tool::tiltUp},{VK_DOWN,Tool::tiltDown},
        {VK_PRIOR,Tool::rangeUp},{VK_NEXT,Tool::rangeDown},{'G',Tool::graph},{'I',Tool::inherit},{'E',Tool::toggle},
        {VK_F8,Tool::exportLog},{VK_F5,Tool::save},{VK_F7,Tool::pack},{VK_F9,Tool::load},{VK_SPACE,Tool::play},
        {VK_OEM_PERIOD,Tool::advance},{'F',Tool::switchPower},{'A',Tool::demo},{'Y',Tool::allow},
        {'N',Tool::deny},{'M',Tool::online},{'D',Tool::disconnect}})
        if(k[key]){action(op);return;}
}
void Panel::update(uint64_t ns,double radarW){
    lastW_=radarW;
    if(paused){
        if(single_){meter.step(doc.layout(),reversed,radarW);single_=false;}
        return;
    }
    single_=false;clock.advance(ns);
    clock.settle(9,[&](uint64_t){meter.step(doc.layout(),reversed,radarW);return true;});
    timings.push_back({chosen,doc.revision(),meter.ticks(),ns,clock.due(),radarW+1.92*
        (doc.layout().level(west,reversed)+doc.layout().level(east,reversed))});
    if(timings.size()>600)timings.pop_front();
}
void Panel::draw(bool diagram){
    marks.clear();
    auto box=[&](double x,double y,double w,double h,unsigned color,Tool tool=Tool::none){
        marks.push_back({Mark::Kind::box,x,y,w,h,0,color,{},tool});
    };
    auto line=[&](double x,double y,double u,double v,double thickness,unsigned color){
        marks.push_back({Mark::Kind::line,x,y,u,v,thickness,color});
    };
    auto text=[&](double x,double y,double size,unsigned color,std::wstring label){
        marks.push_back({Mark::Kind::text,x,y,0,0,size,color,std::move(label)});
    };
    constexpr unsigned bg=0x0d1825,panel=0x112234,edge=0x283e51,muted=0x9cb4c7,bright=0xf0f6fc,mint=0x69ead2,
        dim=0x1b3447,gold=0xffc470,blue=0x84bffa,focus=0x174349;
    auto button=[&](double x,double y,double w,Tool tool,std::wstring label,bool hot=false){
        box(x,y,w,36,hot?mint:dim,tool);text(x+12,y+8,17,hot?bg:bright,std::move(label));
    };
    const auto& l=doc.layout();const auto& r=l.at(chosen);const auto& station=l.at(console);
    const bool power=station.active&&(bool(station.value)!=reversed);
    if(diagram){
        box(0,0,width,height,0x152c36);
        for(int y=80;y<705;y+=40)line(300,y,1200,y,1,0x1a3741);
        for(int x=300;x<1200;x+=40)line(x,80,x,711,1,0x1a3741);
        box(626,96,240,587,0x344450);box(637,96,3,587,muted);box(852,96,3,587,muted);
        for(int i=0;i<8;++i)box(744,108+i*57,5,30,bright);
        for(int i=0;i<16;++i){
            for(auto id:{west,east}){
                const int lamp=l.level(id,reversed),x=id==west?612:870,y=117+i*35;
                const unsigned col=lamp?0x353317u+unsigned(lamp)*0x020201u:dim;
                box(x,y,10,10,col,id==west?Tool::westBank:Tool::eastBank);
            }
        }
        text(716,557,52,bright,L"36");for(int i=0;i<10;++i)box(655+19*i,615,9,36,bright);
        text(348,111,19,mint,L"RWY   36    /    东屿");text(348,145,16,muted,L"灯组布置    ·    平面预览");
        box(966,491,156,102,panel,Tool::station);
        text(984,504,16,muted,L"3600    /    总闸");text(984,539,22,power?mint:gold,power?L"供电中":L"已断开");
        line(878,549,966,549,2,power?mint:edge);
        box(940,198,214,126,panel,Tool::device);
        text(960,218,17,blue,L"1256    /    WX");text(960,256,24,bright,std::format(L"{} NM",l.at(radar).range));
        text(960,292,16,muted,std::format(L"TILT {:+}°    GAIN {:+}",l.at(radar).tilt,l.at(radar).value));
    }
    box(0,0,width,70,bg);box(22,18,6,34,mint);
    text(44,17,22,bright,L"MAJOTO    /    机场编辑器");
    text(355,22,17,doc.dirty()?gold:muted,doc.dirty()?L"东屿   ·   未保存":L"东屿   /   RWY 36");
    button(596,17,88,Tool::undo,L"撤销");button(692,17,88,Tool::redo,L"重做");
    button(799,17,124,Tool::save,L"F5  保存");button(931,17,122,Tool::load,L"F9  读取");
    button(1061,17,136,Tool::pack,L"F7  打包");
    button(1218,17,162,Tool::play,paused?L"Space  运行":L"Space  暂停",true);
    button(1388,17,126,Tool::advance,L".    单步");
    box(18,89,274,588,bg);text(39,109,17,mint,L"场景树   /   04");
    constexpr const wchar_t* names[]={L"西侧边灯",L"东侧边灯",L"跑道灯总闸",L"机载气象雷达"};
    int selected=0;
    for(int i=0;i<4;++i){
        auto id=tree[i];const bool picked=id==chosen;int y=153+65*i;
        box(28,y,254,58,picked?focus:panel,Tool(int(Tool::westBank)+i));
        if(picked){selected=i;box(28,y,4,58,mint);}
        text(45,y+16,18,picked?mint:bright,std::format(L"{}    {}",i+1,names[i]));
        text(223,y+19,14,muted,std::to_wstring(id));
    }
    text(39,441,16,muted,L"资源与依赖");box(39,477,224,1,edge);
    text(39,501,18,bright,chosen==radar?L"Trident 1E   /   256":L"AcademyFields.wi");
    text(39,538,16,muted,chosen==radar?L"供电    RF    气象":chosen==console?L"3601    +    3602":L"3600    /    总闸");
    text(39,579,16,muted,chosen==radar?L"设备覆盖   /   飞机 A":L"灯组    16 × 12 W");
    button(38,624,232,Tool::switchPower,power?L"F    测试断电":L"F    测试恢复");
    box(1200,89,318,588,bg);text(1222,111,16,mint,std::format(L"对象属性   /   {}",chosen));
    text(1222,152,25,bright,names[selected]);button(1400,149,94,Tool::toggle,r.active?L"已启用":L"已停用",r.active);
    text(1222,218,17,muted,chosen==radar?L"增益    /    GAIN":r.parent?L"灯光亮度    /    %":L"初始开关状态");
    auto row=[&](int y,Tool down,Tool up,std::wstring label){
        button(1222,y,46,down,L"−");button(1444,y,46,up,L"+");text(1296,y+6,19,bright,std::move(label));
    };
    row(253,Tool::lower,Tool::raise,chosen==console?(r.value?L"接通":L"断开"):r.value==-1&&r.parent?
        std::format(L"继承  {}",l.standard):std::to_wstring(r.value));
    if(chosen==radar){
        text(1222,312,16,muted,L"量程    /    NM");row(343,Tool::rangeDown,Tool::rangeUp,std::to_wstring(r.range));
        text(1222,405,16,muted,L"俯仰    /    °");row(435,Tool::tiltDown,Tool::tiltUp,std::to_wstring(r.tilt));
    }else{
        text(1222,312,16,muted,L"工程默认亮度    /    %");
        row(343,Tool::defaultDown,Tool::defaultUp,std::to_wstring(l.standard));
        if(r.parent)button(1222,416,268,Tool::inherit,L"I    恢复工程继承");
        else text(1222,419,16,gold,L"控制两组边灯");
    }
    box(1222,494,268,1,edge);text(1222,516,16,blue,L"AI    /    修改预览");
    button(1222,557,126,Tool::demo,L"A   演练");button(1356,557,134,Tool::online,L"M   模型");
    button(1222,606,268,Tool::disconnect,L"D    断开并撤销授权");
    box(18,692,1500,150,bg);
    text(39,710,16,mint,L"数值节点   /   120 Hz");
    button(269,702,121,Tool::graph,graphVisible?L"G    曲线":L"G    节点");
    auto sample=meter.curve.empty()?Sample{}:meter.curve.back();
    sample.port=1.92*l.level(west,reversed);sample.starboard=1.92*l.level(east,reversed);
    sample.total=sample.port+sample.starboard+lastW_;
    text(39,750,18,bright,std::format(L"灯组  {:.1f} W    +    雷达  {:.1f} W",sample.port+sample.starboard,lastW_));
    text(39,790,17,muted,std::format(L"总功率  {:.1f} W    /    {:.1f} J",sample.total,sample.energy));
    box(415,710,574,110,panel);
    if(graphVisible){
        line(533,736,588,763,2,mint);line(533,796,588,763,2,blue);line(711,763,796,763,2,muted);
        box(425,718,113,37,focus,Tool::station);box(425,774,113,37,dim,Tool::device);
        text(438,727,16,mint,L"3600  灯组");text(438,783,16,blue,L"1256  WX");
        box(588,734,135,60,dim);box(789,734,185,60,dim);
        text(604,738,15,muted,L"加法    W");text(604,765,16,bright,std::format(L"{:.1f}",sample.total));
        text(804,738,15,muted,L"时间积分    J");text(804,765,16,bright,std::format(L"{:.2f}",sample.energy));
    }else{
    for(int i=1;i<4;++i)box(416,710+27*i,572,1,edge);
    auto point=[](double v){return 814.-std::min(v/800.,1.)*96.;};
    const auto count=meter.curve.size();
    for(size_t i=1;i<count;++i){
        const double x=426.+550.*double(i-1)/599.;
        line(x,point(meter.curve[i-1].total),x+550./599.,point(meter.curve[i].total),2,mint);
    }
    if(count)box(423.+550.*double(count-1)/599.,point(sample.total)-3,6,6,mint);
    }
    text(1018,709,16,muted,std::format(L"{}   {:.3f} s    {} 步    帧 {:.1f} ms    欠 {}",
        paused?L"暂停":L"运行",double(meter.ticks())/120.,meter.ticks(),
        timings.empty()?0.:double(timings.back().elapsed)/1.e6,clock.due()));
    text(1018,753,17,bright,status);
    text(1018,796,16,muted,diagram?L"独立编辑器    /    F8   导出计时":L"F6   试玩和返回    V   视角    F8   导出计时");
    if(auto& review=doc.preview()){
        const auto& after=review->next.at(chosen);
        box(470,249,554,304,bg);box(470,249,554,4,gold);
        text(499,277,20,gold,rehearsal?L"离线演练   /   确认修改":L"模型建议   /   确认修改");
        auto show=[&](int value){return r.parent&&value<0?std::wstring(L"继承"):std::to_wstring(value);};
        text(499,328,19,bright,std::format(L"{}   {}      {}   →   {}",chosen,names[selected],show(r.value),show(after.value)));
        if(r.parent)text(499,366,18,muted,std::format(L"依赖   3600   总闸      {}   →   {}",station.value,review->next.at(console).value));
        text(499,410,17,blue,review->power?L"含设备操作    /    需要整组授权":L"局部外观    /    需要确认");
        button(499,477,228,Tool::deny,L"N    全部拒绝");button(750,477,245,Tool::allow,L"Y    整组应用",true);
    }
}
}
