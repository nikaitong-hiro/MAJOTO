#include "Editor/Review.hpp"
#include <algorithm>
#include <stdexcept>

namespace ge::editor {
Review::Review(Document& doc,Proposal proposal):doc_(doc),base_(doc.epoch()),pending_(proposal){
    if(doc.mode()!=Mode::edit) throw std::logic_error("stop play to review changes");
    if(proposal.replace_bridge && !proposal.threshold) throw std::invalid_argument("missing dependent policy");
    if(proposal.light && !proposal.together){
        doc_.lighting(*proposal.light);
        base_=doc_.epoch();
        pending_.light.reset();
    }
    open_=pending_.light || pending_.threshold || pending_.roughness;
}
assets::Package Review::stage() const{
    if(!open_ || stale() || doc_.mode()!=Mode::edit) throw std::logic_error("preview expired");
    auto candidate=doc_.package();
    auto id=physics::initial(candidate.scene).bridge.id;
    auto& bridge=*std::find_if(candidate.scene.objects.begin(),candidate.scene.objects.end(),
        [id](auto& item){return item.id==id;});
    if(pending_.light) candidate.light=*pending_.light;
    if(pending_.replace_bridge){
        constexpr scene::Id steel=15001;
        auto found=std::find_if(candidate.assets.begin(),candidate.assets.end(),[=](auto& a){return a.id==steel;});
        if(found==candidate.assets.end())
            candidate.assets.push_back({steel,0,1,0x98aab8,391,"Reinforced deck",{.35,.81}});
        else if(found->name!="Reinforced deck") throw std::invalid_argument("reinforced deck asset ID taken");
        bridge.asset=steel;
        bridge.name="Reinforced span";
    }
    if(pending_.threshold){
        if(*pending_.threshold<1000 || *pending_.threshold>50000)
            throw std::invalid_argument("bridge threshold must be 1000..50000");
        bridge.body.strength=*pending_.threshold;
        candidate.bridge_header=true;
    }
    if(pending_.roughness){
        for(auto& asset:candidate.assets) if(asset.id==bridge.asset) asset.surface.roughness=*pending_.roughness;
    }
    candidate.validate();physics::initial(candidate.scene);
    return candidate;
}
assets::Package Review::preview(){auto result=stage();seen_=true;return result;}
void Review::approve(){
    if(!seen_) throw std::logic_error("preview required");
    auto next=stage();
    doc_.commit(std::move(next));
    open_=false;
}
}
