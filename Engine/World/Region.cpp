#include "World/Region.hpp"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <locale>
#include <set>
#include <sstream>
#include <stdexcept>

namespace ge::world {
namespace {
constexpr std::size_t limit=65536;
void check(bool ok,const char* reason="invalid region record"){
    if(!ok)throw std::runtime_error(reason);
}
bool valid(Feature f){
    return f.id&&std::size_t(f.layer)<std::size_t(Layer::Count)&&
        std::isfinite(f.point.x)&&std::isfinite(f.point.y)&&std::isfinite(f.point.z)&&
        std::isfinite(f.radius)&&f.radius>0&&std::isfinite(f.value);
}
void verify(const DataFrame& a,const DataFrame& b){
    check(a.dataset==b.dataset,"region dataset mismatch");
    check(a.heightDatum==b.heightDatum,"region height datum mismatch");
    check(a.windModel==b.windModel,"region wind model mismatch");
    check(a.anchor.latitude_deg==b.anchor.latitude_deg&&a.anchor.longitude_deg==b.anchor.longitude_deg&&
          a.anchor.height_m==b.anchor.height_m,"region anchor mismatch");
}
}
Region::Region(DataFrame frame,Layers layers):frame_(frame),layers_(std::move(layers)){validate();}
void Region::validate()const{
    check(frame_.dataset&&frame_.heightDatum&&frame_.windModel);
    (void)space::SurfaceFrame(frame_.anchor);
    std::map<Id,Layer> owners;
    for(std::size_t i=0;i<layers_.size();++i){
        auto& l=layers_[i];
        check(l.revision&&unsigned(l.mode)<=unsigned(Update::Independent)&&l.base.size()<=limit);
        for(auto& [id,f]:l.base)
            check(valid(f)&&id==f.id&&i==std::size_t(f.layer)&&owners.emplace(id,f.layer).second,
                "duplicate or invalid source feature");
    }
    check(changes_.size()<=limit&&alarms_.size()<=limit);
    for(auto& [id,c]:changes_){
        auto& f=c.feature;
        check(valid(f)&&id==f.id&&layers_[std::size_t(f.layer)].mode!=Update::Sync);
        check(!owners.contains(id)||owners.at(id)==f.layer,"feature moved between layers");
    }
    check(lastEvent_>=completed_&&lastEvent_-completed_==alarms_.size());
    for(auto& [id,a]:alarms_){
        auto f=find(a.subject);
        check(id&&id<=lastEvent_&&a.due>tick_&&std::isfinite(a.value)&&f&&
            layers_[std::size_t(f->layer)].mode!=Update::Sync,"invalid pending region event");
    }
}
const Feature* Region::find(Id id)const{
    if(auto it=changes_.find(id);it!=changes_.end())return it->second.removed?nullptr:&it->second.feature;
    for(auto& l:layers_)if(auto it=l.base.find(id);it!=l.base.end())return &it->second;
    return nullptr;
}
std::vector<Feature> Region::features()const{
    std::vector<Feature> out;
    for(auto& l:layers_)for(auto& [id,f]:l.base)if(!changes_.contains(id))out.push_back(f);
    for(auto& [id,c]:changes_)if(!c.removed)out.push_back(c.feature);
    return out;
}
void Region::put(Feature f){
    check(valid(f)&&layers_[std::size_t(f.layer)].mode!=Update::Sync,"read-only or invalid feature");
    if(auto old=find(f.id))check(old->layer==f.layer);
    if(auto it=changes_.find(f.id);it!=changes_.end())check(it->second.feature.layer==f.layer);
    else check(changes_.size()<limit);
    changes_[f.id]={f,false};
}
void Region::erase(Id id){
    auto f=find(id);
    check(f!=nullptr,"missing region feature");
    put(*f);
    changes_.at(id).removed=true;
    for(auto it=alarms_.begin();it!=alarms_.end();){
        if(it->second.subject==id){it=alarms_.erase(it);++completed_;}
        else ++it;
    }
}
void Region::ingest(Layer layer,Id revision,std::vector<Feature> source){
    auto i=std::size_t(layer);
    const auto& l=layers_.at(i);
    if(l.mode==Update::Independent)return;
    check(revision>l.revision,"stale region update");
    auto next=*this;
    auto& dst=next.layers_[i];
    dst.revision=revision;
    dst.base.clear();
    for(auto f:source)check(dst.base.emplace(f.id,f).second,"duplicate region feature");
    next.validate();
    *this=std::move(next);
}
Id Region::schedule(Id subject,Id due,double value){
    auto f=find(subject);
    check(f&&due>tick_&&std::isfinite(value)&&alarms_.size()<limit&&lastEvent_<UINT64_MAX);
    // Pin the edited object even when the next source omits it.
    put(*f);
    alarms_.emplace(++lastEvent_,Alarm{subject,due,value});
    return lastEvent_;
}
std::vector<Id> Region::advance(Id to){
    check(to>=tick_,"region clock reversed");
    std::vector<Id> fired;
    for(auto& [id,a]:alarms_)if(a.due<=to)fired.push_back(id);
    std::sort(fired.begin(),fired.end(),[&](Id a,Id b){
        auto x=alarms_.at(a).due,y=alarms_.at(b).due;
        return x==y?a<b:x<y;
    });
    for(auto id:fired){
        auto a=alarms_.at(id);
        changes_.at(a.subject).feature.value=a.value;
        alarms_.erase(id);
        ++completed_;
    }
    tick_=to;
    return fired;
}
std::string Region::save()const{
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out<<std::setprecision(17)<<"MJR1 "<<frame_.dataset<<' '<<frame_.heightDatum<<' '<<frame_.windModel
       <<' '<<frame_.anchor.latitude_deg<<' '<<frame_.anchor.longitude_deg<<' '<<frame_.anchor.height_m<<'\n';
    auto emit=[&](const Feature& f){
        out<<f.id<<' '<<int(f.layer)<<' '<<f.point.x<<' '<<f.point.y<<' '<<f.point.z<<' '<<f.radius<<' '<<f.value<<'\n';
    };
    for(auto& l:layers_){
        out<<l.revision<<' '<<int(l.mode)<<' '<<l.base.size()<<'\n';
        for(auto& [id,f]:l.base)emit(f);
    }
    out<<changes_.size()<<'\n';
    for(auto& [id,c]:changes_){out<<c.removed<<' ';emit(c.feature);}
    out<<tick_<<' '<<lastEvent_<<' '<<completed_<<' '<<alarms_.size()<<'\n';
    for(auto& [id,a]:alarms_)out<<id<<' '<<a.subject<<' '<<a.due<<' '<<a.value<<'\n';
    return out.str();
}
Region Region::load(std::string_view bytes,const DataFrame& expected){
    check(bytes.size()<=64*1024*1024);
    std::istringstream in{std::string(bytes)};
    in.imbue(std::locale::classic());
    in.exceptions(std::ios::failbit|std::ios::badbit);
    DataFrame frame;
    std::string tag;
    in>>tag>>frame.dataset>>frame.heightDatum>>frame.windModel
      >>frame.anchor.latitude_deg>>frame.anchor.longitude_deg>>frame.anchor.height_m;
    check(tag=="MJR1");
    verify(frame,expected);
    auto count=[&](){std::size_t n;in>>n;check(n<=limit);return n;};
    auto read=[&](){
        Feature f;int layer;
        in>>f.id>>layer>>f.point.x>>f.point.y>>f.point.z>>f.radius>>f.value;
        f.layer=Layer(layer);check(valid(f));return f;
    };
    Layers layers;
    for(auto& l:layers){
        int mode;in>>l.revision>>mode;l.mode=Update(mode);
        for(auto n=count();n;--n){auto f=read();check(l.base.emplace(f.id,f).second);}
    }
    Region result(frame,std::move(layers));
    for(auto n=count();n;--n){
        bool removed;in>>removed;
        auto f=read();check(result.changes_.emplace(f.id,Change{f,removed}).second);
    }
    in>>result.tick_>>result.lastEvent_>>result.completed_;
    for(auto n=count();n;--n){
        Id id;Alarm a;
        in>>id>>a.subject>>a.due>>a.value;check(result.alarms_.emplace(id,a).second);
    }
    result.validate();
    check(result.save()==bytes,"noncanonical region record");
    return result;
}
}
