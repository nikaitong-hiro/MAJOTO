#include "Editor/Document.hpp"
#include "Platform/Platform.hpp"
#include <stdexcept>
namespace ge::editor {
Document::Document(assets::Package package):package_(std::move(package)),saved_(serialize(package_)){
    selected_=physics::initial(package_.scene).bridge.id;
}
void Document::require_edit() const{
    if(mode_!=Mode::edit) throw std::logic_error("stop play before editing the source");
}
void Document::select(scene::Id id){
    package_.scene.get(id);
    selected_=id;
}
void Document::replace(const scene::Record& item){
    auto candidate=package_.scene;
    for(auto& r:candidate.objects) if(r.id==item.id){
        r=item;
        scene::validate(item);
        physics::initial(candidate);
        candidate.revision++;
        package_.scene=std::move(candidate);
        return;
    }
    throw std::invalid_argument("object no longer present");
}
void Document::change(scene::Record item){
    require_edit();
    auto before=selected();
    if(item.id!=before.id || item.asset!=before.asset || item.kind!=before.kind || item.target!=before.target)
        throw std::invalid_argument("immutable object identity");
    auto next=history_;
    next.resize(cursor_);
    next.push_back({before,item});
    replace(item);
    history_=std::move(next);
    ++cursor_;++epoch_;
}
void Document::restore(assets::Package candidate){
    candidate.scene.revision=package_.scene.revision+1;
    package_=std::move(candidate);
}
void Document::commit(assets::Package candidate){
    require_edit();
    candidate.validate();
    physics::initial(candidate.scene);
    if(serialize(candidate)==serialize(package_)) return;
    Change item{selected(),candidate.scene.get(selected_)};
    item.batch=std::make_shared<const std::pair<assets::Package,assets::Package>>(package_,candidate);
    auto next=history_;next.resize(cursor_);
    next.push_back(std::move(item));
    restore(std::move(candidate));
    history_=std::move(next);++cursor_;++epoch_;
}
void Document::lighting(unsigned preset){
    auto next=package_;next.light=preset;commit(std::move(next));
}
bool Document::dirty() const{return serialize(package_)!=saved_;}
void Document::surface(scene::Id asset,assets::Surface value){
    auto next=package_;
    next.asset(asset);
    for(auto& a:next.assets) if(a.id==asset) a.surface=value;
    next.validate();
    next.scene.revision++;
    package_=std::move(next);
}
void Document::change_surface(assets::Surface value){
    require_edit();
    auto record=selected();
    auto old=package_.asset(record.asset).surface;
    if(old==value) return;
    auto next=history_;next.resize(cursor_);
    next.push_back({record,record,record.asset,old,value});
    surface(record.asset,value);
    history_=std::move(next);++cursor_;++epoch_;
}
void Document::change_flow(logic::Graph flow){
    require_edit();
    if(flow==package_.flow) return;
    logic::Program validate(flow);
    Change change{selected(),selected()};
    change.graphs.emplace(package_.flow,flow);
    auto next=history_;next.resize(cursor_);
    next.push_back(std::move(change));
    package_.flow=std::move(flow);
    history_=std::move(next);++cursor_;++epoch_;
}
void Document::undo(){
    require_edit();
    if(!can_undo()) return;
    auto& change=history_[cursor_-1];
    if(change.batch) restore(change.batch->first);
    else if(change.graphs) package_.flow=change.graphs->first;
    else if(change.material) surface(change.material,change.previous);else replace(change.before);
    selected_=change.before.id;--cursor_;++epoch_;
}
void Document::redo(){
    require_edit();
    if(!can_redo()) return;
    auto& change=history_[cursor_];
    if(change.batch) restore(change.batch->second);
    else if(change.graphs) package_.flow=change.graphs->second;
    else if(change.material) surface(change.material,change.current);else replace(change.after);
    selected_=change.after.id;++cursor_;++epoch_;
}
void Document::save(const std::filesystem::path& file){
    require_edit();
    auto source=serialize(package_);
    if(serialize(assets::parse(source))!=source) throw std::logic_error("source validation failed");
    platform::replace_file(file,std::as_bytes(std::span(source)));
    saved_=std::move(source);
}
void Document::publish(const std::filesystem::path& file) const{
    require_edit();
    auto bytes=cook(package_);
    if(serialize(assets::unpack(bytes))!=serialize(package_)) throw std::logic_error("package validation failed");
    platform::replace_file(file,bytes);
}
void Document::play_pause(){
    if(mode_==Mode::edit){
        auto bin=assets::unpack(cook(package_));
        runtime_=std::make_unique<world::Valley>(bin.scene,bin.flow.policy,bin.flow);
        mode_=Mode::play;
    }else mode_=mode_==Mode::play?Mode::paused:Mode::play;
}
void Document::reset(){runtime_.reset();mode_=Mode::edit;}
void Document::update(double seconds){if(mode_==Mode::play) runtime_->update(seconds);}
scene::Snapshot Document::snapshot() const{return runtime_?runtime_->snapshot():package_.scene;}
}
