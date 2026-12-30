#include "Logic/Flow.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>
#include <unordered_map>
namespace ge::logic {
namespace {
using enum Op;
constexpr std::string_view names[]={"Fracture","ReadImpulse","ReadStrength","Constant","AtLeast","PlayerPresent","CloseRoad","Alarm"};
}
std::string_view label(Op op){
    if(unsigned(op)>=std::size(names)) throw std::invalid_argument("unknown graph operation");
    return names[unsigned(op)];
}
Op operation(std::string_view name){
    for(unsigned i=0;i<std::size(names);++i) if(name==names[i]) return Op(i);
    throw std::invalid_argument("unknown node type: "+std::string(name));
}
bool branch(Op op){return op==at_least || op==present;}
Graph Graph::bridge(){
    return {{},{
        {1,fracture,2,0,0,0,4,10},
        {2,impulse,3,0,0,0,37,10},
        {3,at_least,4,0,0,0,70,10},
        {4,close_road,5,0,0,0,70,58},
        {5,present,6,0,0,0,37,58},
        {6,alarm,0,0,0,0,4,58}
    }};
}
Node& Graph::node(unsigned id){
    for(auto& n:nodes) if(n.id==id) return n;
    throw std::invalid_argument("missing node "+std::to_string(id));
}
void Graph::erase(unsigned id){
    if(node(id).op==fracture) throw std::invalid_argument("event root cannot be deleted");
    std::erase_if(nodes,[&](const auto& n){return n.id==id;});
    for(auto& n:nodes){
        if(n.next==id)n.next=0;
        if(n.otherwise==id)n.otherwise=0;
    }
}
void Graph::connect(unsigned source,bool negative,unsigned target){
    auto& n=node(source);
    if(negative && !branch(n.op)) throw std::invalid_argument("missing condition output");
    auto& port=negative?n.otherwise:n.next;
    auto previous=port;
    port=target;
    try{Program check(*this);}catch(...){port=previous;throw;}
}
Program::Program(const Graph& graph){
    if(graph.nodes.empty() || graph.nodes.size()>64) throw std::invalid_argument("graph must contain 1..64 nodes");
    std::unordered_map<unsigned,unsigned> ids;
    code_.push_back({}); // index zero terminates a path
    for(auto& n:graph.nodes){
        label(n.op);
        unsigned pc=unsigned(code_.size());
        if(!n.id || n.id>1000000 || !ids.emplace(n.id,pc).second) throw std::invalid_argument("invalid or duplicate node ID");
        if(n.x<0 || n.x>100 || n.y<0 || n.y>100 || n.slot>=4 || !(std::abs(n.value)<=1.e12))
            throw std::invalid_argument("invalid node fields #"+std::to_string(n.id));
        if(n.otherwise && !branch(n.op)) throw std::invalid_argument("non-branch node has a false port");
        if(n.op==fracture){
            if(start_) throw std::invalid_argument("duplicate event root");
            start_=pc;
        }
        code_.push_back({n,0,0});
    }
    if(!start_) throw std::invalid_argument("missing Fracture event");
    auto address=[&](unsigned id){
        if(!id) return 0u;
        auto it=ids.find(id);
        if(it==ids.end()) throw std::invalid_argument("missing connection target #"+std::to_string(id));
        if(it->second==start_) throw std::invalid_argument("cannot connect to event root");
        return it->second;
    };
    for(auto& op:code_){op.yes=address(op.node.next);op.no=address(op.node.otherwise);}
    std::vector<int> state(code_.size());
    auto visit=[&](auto&& self,unsigned pc)->void{
        if(!pc || state[pc]==2) return;
        if(state[pc]==1) throw std::invalid_argument("node cycle #"+std::to_string(code_[pc].node.id));
        state[pc]=1;
        self(self,code_[pc].yes);self(self,code_[pc].no);
        state[pc]=2;
    };
    for(unsigned i=1;i<code_.size();++i) visit(visit,i);
}
Execution Program::run(Event event,Variables initial) const{
    if(!std::isfinite(event.impulse) || !std::isfinite(event.limit)) throw std::invalid_argument("invalid graph event");
    Execution result;
    result.variables=initial;
    for(auto pc=start_;pc;){
        auto& op=code_[pc];
        auto& n=op.node;
        auto& value=result.variables[n.slot];
        result.trace.push_back(n.id);
        bool pass=true;
        switch(n.op){
            case fracture:break;
            case impulse:value=event.impulse;break;
            case limit:value=event.limit;break;
            case constant:value=n.value;break;
            case at_least:pass=value>=n.value;break;
            case present:pass=event.present;break;
            case close_road:result.close=true;break;
            case alarm:result.alarm=true;break;
        }
        pc=pass?op.yes:op.no;
    }
    return result;
}
}
