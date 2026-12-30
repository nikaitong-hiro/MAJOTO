#include "Airport.hpp"
#include "Platform/Platform.hpp"
#include <algorithm>
#include <sstream>
#include <format>
#include <utility>
namespace ge::airport {
namespace {
void require(bool condition){if(!condition)throw std::invalid_argument("invalid airport scene");}
std::span<const std::byte> bytes(std::string_view s){return std::as_bytes(std::span(s.data(),s.size()));}
uint32_t digest(std::span<const std::byte> data){
    uint32_t h=2166136261u;
    for(auto v:data)h=(h^std::to_integer<unsigned>(v))*16777619u;
    return h;
}
}
const Record& Layout::at(Id id)const{
    for(const auto& r:objects)if(r.id==id)return r;
    throw std::out_of_range("airport object");
}
Record& Layout::at(Id id){return const_cast<Record&>(std::as_const(*this).at(id));}
int Layout::level(Id id,bool reversed)const{
    const auto& light=at(id);
    const auto& parent=at(light.parent);
    if(!parent.active||!light.active||(bool(parent.value)==reversed))return 0;
    return light.value<0?standard:light.value;
}
void Layout::check()const{
    require(standard>=0&&standard<=100);
    for(auto id:tree){
        const auto& o=at(id);
        if(id==radar){
            require(!o.parent&&o.value>=-3&&o.value<=3&&o.tilt>=-15&&o.tilt<=15);
            require(o.range==10||o.range==20||o.range==40||o.range==80);
        }else{
            require(!o.range&&!o.tilt);
            if(id==console)require(!o.parent&&(o.value==0||o.value==1));
            else require(o.parent==console&&o.value>=-1&&o.value<=100);
        }
    }
}
std::string source(const Layout& s){
    s.check();
    std::string data=std::format("MAJOTO_AIRPORT 1\nsite 0 36 {}\n",s.standard);
    for(auto id:tree){
        auto& o=s.at(id);
        data+=std::format("object {} {} {} {} {} {}\n",id,o.parent,o.value,o.range,o.tilt,int(o.active));
    }
    return data;
}
Layout decode(std::string_view data){
    require(data.size()<=2048);
    std::istringstream in{std::string(data)};
    Layout next;
    std::string tag;
    int version{},site{},rw{};
    require(bool(in>>tag>>version)&&tag=="MAJOTO_AIRPORT"&&version==1);
    require(bool(in>>tag>>site>>rw>>next.standard)&&tag=="site"&&!site&&rw==36);
    std::array<bool,4> found{};
    for(int i=0;i<4;++i){
        Record r;
        require(bool(in>>tag>>r.id>>r.parent>>r.value>>r.range>>r.tilt>>r.active)&&tag=="object");
        auto it=std::find(tree.begin(),tree.end(),r.id);
        require(it!=tree.end());
        const auto index=size_t(it-tree.begin());
        require(!found[index]);found[index]=true;next.objects[index]=r;
    }
    require((in>>std::ws).eof());next.check();return next;
}
std::vector<std::byte> cook(const Layout& layout){
    // Fixed-width little-endian data, independent of compiler padding and editor state.
    layout.check();
    std::vector<std::byte> output;
    auto push=[&](uint32_t n){for(int b=0;b<32;b+=8)output.push_back(std::byte((n>>b)&255u));};
    push(0x31414a4d);push(1);push(36);push(uint32_t(layout.standard));
    for(auto id:tree){
        const auto& o=layout.at(id);
        push(uint32_t(id));push(uint32_t(o.parent));push(uint32_t(o.value+3));
        push(uint32_t(o.range));push(uint32_t(o.tilt+15));push(unsigned(o.active));
    }
    push(digest(output));return output;
}
Layout unpack(std::span<const std::byte> data){
    require(data.size()==116);
    size_t i=0;
    auto pop=[&]{
        uint32_t v=0;
        for(int b=0;b<32;b+=8)v|=std::to_integer<uint32_t>(data[i++])<<b;
        return v;
    };
    auto number=[&]{auto n=pop();require(n<=10000);return int(n);};
    require(pop()==0x31414a4d&&pop()==1&&pop()==36);
    Layout result;result.standard=number();
    for(auto& o:result.objects){
        require(pop()==o.id);o.parent=pop();o.value=number()-3;o.range=number();o.tilt=number()-15;
        const int active=number();require(active<=1);o.active=active!=0;
    }
    require(pop()==digest(data.first(112)));result.check();return result;
}
Layout read(const fs::path& p,bool packed){
    const auto data=platform::read_file(p,2048);
    require(!data.empty());
    return packed?unpack(data):decode({reinterpret_cast<const char*>(data.data()),data.size()});
}
void store(const fs::path& p,const Layout& layout,bool packed){
    if(!p.parent_path().empty())fs::create_directories(p.parent_path());
    if(packed)platform::replace_file(p,cook(layout));
    else platform::replace_file(p,bytes(source(layout)));
}
void Document::invalidate(){++serial_;preview_.reset();}
void Document::open(const Layout& s){
    s.check();auto canonical=decode(source(s));
    invalidate();++revision_;current_=saved_=canonical;cursor_=0;history_.clear();
}
void Document::save(const fs::path& path){store(path,current_,false);saved_=current_;}
void Document::commit(const Layout& data){
    auto canonical=decode(source(data));
    if(canonical==current_)return;
    if(history_.size()==cursor_)history_.push_back(current_);
    else{history_[cursor_]=current_;history_.resize(cursor_+1);}
    ++cursor_;
    if(cursor_>256){history_.erase(history_.begin());--cursor_;}
    invalidate();++revision_;current_=canonical;
}
bool Document::undo(){
    if(!canUndo())return false;
    std::swap(history_[--cursor_],current_);++revision_;invalidate();return true;
}
bool Document::redo(){
    if(!canRedo())return false;
    std::swap(history_[cursor_++],current_);++revision_;invalidate();return true;
}
Ticket Document::ask(Id id,const std::string& project){
    const auto& o=current_.at(id);
    const auto path="Airport/"+std::to_string(id);
    const bool lamp=o.parent!=0;
    std::string bounds=lamp?"-1..100":id==radar?"-3..3":"0..1";
    ai::Request request{lamp?ai::Task::material:ai::Task::scene,project,{},true};
    request.parts.push_back({std::format("id {} value {} bounds {}",id,o.value,bounds),{{path,"setting"}}});
    if(lamp)request.parts.push_back({std::format("Linked switch POWER {}",current_.at(console).value),{{"Airport/3600","setting"}}});
    invalidate();return {revision_,serial_,id,std::move(request)};
}
bool Document::receive(const Ticket& t,std::string_view answer){
    if(t.revision!=revision_||t.serial!=serial_||preview_||answer.size()>120)return false;
    std::istringstream in{std::string(answer)};
    std::string op;Id id{};int value{};
    if(!(in>>op>>id>>value)||op!="SET"||id!=t.id)return false;
    Layout staged=current_;auto& r=staged.at(id);r.value=value;
    bool power=!r.parent;
    if(!(in>>std::ws).eof()){
        if(!r.parent||!(in>>op>>value)||op!="POWER"||!(in>>std::ws).eof())return false;
        staged.at(console).value=value;power=true;
    }
    try{staged.check();}catch(const std::invalid_argument&){return false;}
    preview_=Review{t,staged,power};return true;
}
bool Document::accept(bool devicePermission){
    if(!preview_||preview_->ticket.revision!=revision_||preview_->ticket.serial!=serial_)return false;
    if(preview_->power&&!devicePermission){invalidate();return false;}
    auto copy=preview_->next;
    invalidate();commit(copy);return true;
}
Meter::Meter():graph_(1,1./120.,{
    {"3601.watts",num::Op::input,num::watt},{"3602.watts",num::Op::input,num::watt},
    {"1256.watts",num::Op::input,num::watt},{"3600.watts",num::Op::add,num::watt,{0,1}},
    {"airport.total",num::Op::add,num::watt,{3,2}},{"airport.energy",num::Op::integral,num::joule,{4}}
}){}
void Meter::step(const Layout& l,bool reversed,double radarW){
    // Sixteen 12 W game lamps per bank. Aircraft and runway power are metered separately.
    std::array<num::Value,3> v{{{1.92*l.level(west,reversed),num::watt},{1.92*l.level(east,reversed),num::watt},{radarW,num::watt}}};
    if(auto issue=graph_.commit(ticks()+1,v))throw std::logic_error(issue.reason);
    curve.push_back({v[0].x,v[1].x,v[2].x,graph_.read(4).x,graph_.read(5).x});
    if(curve.size()>600)curve.pop_front();
}
}
