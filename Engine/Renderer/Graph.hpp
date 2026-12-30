#pragma once
#include "RHI/Device.hpp"
#include <functional>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

namespace ge::render {
// Names are logical resource versions. Two writes to one physical attachment
// must form a chain of distinct versions (e.g. sky -> scene -> water).
class Graph {
public:
    enum class Queue { direct,compute,copy };
    using Names=std::vector<std::string>;
    struct Task {
        std::string title;
        Names reads,writes;
        std::function<void()> run;
        Queue queue=Queue::direct;
    };
    struct Plan {
        std::vector<size_t> order;
        std::vector<std::pair<size_t,size_t>> waits;
    };
private:
    Names external_;
    std::vector<Task> tasks_;
public:
    explicit Graph(Names external={}):external_(std::move(external)){}
    void add(Task task){tasks_.push_back(std::move(task));}
    Plan compile(const Names& outputs) const {
        if(outputs.empty()) throw std::invalid_argument("render graph needs an output");
        std::unordered_map<std::string,size_t> producers;
        std::unordered_set<std::string> titles;
        const auto source=tasks_.size();
        auto declare=[&](const auto& name,size_t i){
            if(name.empty() || !producers.emplace(name,i).second)
                throw std::invalid_argument("multiple or unnamed writers: "+name);
        };
        for(auto& key:external_) declare(key,source);
        for(size_t i=0;i<source;++i){
            auto& pass=tasks_[i];
            if(pass.title.empty() || !titles.insert(pass.title).second || pass.writes.empty() || !pass.run)
                throw std::invalid_argument("invalid render pass: "+pass.title);
            for(auto& key:pass.writes) declare(key,i);
        }
        auto writer=[&](const std::string& name){
            if(auto it=producers.find(name);it!=producers.end()) return it->second;
            throw std::invalid_argument("uninitialized render resource: "+name);
        };
        std::vector<unsigned> state(source);
        Plan out;
        auto visit=[&](auto&& self,size_t i,bool live)->void{
            if(i==source || state[i]==2) return;
            if(state[i]==1) throw std::invalid_argument("render graph cycle: "+tasks_[i].title);
            state[i]=1;
            for(auto& name:tasks_[i].reads){
                auto j=writer(name);
                self(self,j,live);
                if(live && j!=source && tasks_[i].queue!=tasks_[j].queue) out.waits.emplace_back(j,i);
            }
            state[i]=2;
            if(live) out.order.push_back(i);
        };
        for(auto& key:outputs) visit(visit,writer(key),true);
        for(size_t i=0;i<source;++i) visit(visit,i,false); // diagnose bad declarations even on culled branches
        return out;
    }
    void execute(rhi::Device& device,const Names& outputs) const{
        auto plan=compile(outputs);
        for(auto i:plan.order) if(tasks_[i].queue!=Queue::direct)
            throw std::logic_error("this backend exposes only the direct queue");
        for(auto i:plan.order){
            const auto& pass=tasks_[i];
            device.begin_range(pass.title);
            pass.run();
            device.end_range();
        }
    }
};
}
