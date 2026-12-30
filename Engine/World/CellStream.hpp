#pragma once
#include "Core/Math.hpp"
#include <array>
#include <chrono>
#include <cmath>
#include <compare>
#include <cstdint>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <stdexcept>
#include <vector>

namespace ge::world {
enum class Channel { Display, Contact, Events };
struct StreamCell {
    int x{},z{};
    Channel channel{};
    auto operator<=>(const StreamCell&)const=default;
};
struct CellBudget {int radius;std::size_t maxBytesPerCell;};

// The caller owns GPU objects. Remove them when the associated ticket expires.
// A worker builds only missing cells, never more than one bounded batch in flight.
template<class Data> class CellStream {
public:
    using Ticket=std::shared_ptr<const Data>;
    using Loader=std::function<Ticket(StreamCell)>;
    using Inventory=std::map<StreamCell,Ticket>;
private:
    struct Pending {std::uint64_t revision;Inventory result;};
    std::array<CellBudget,3> budgets_;
    double side_;
    Inventory live_;
    std::future<Pending> pending_;
    std::uint64_t revision_{};
    std::size_t loads_{},evictions_{},stale_{};
public:
    CellStream(double side,std::array<CellBudget,3> budgets):budgets_(budgets),side_(side){
        if(!(side>0.)||!std::isfinite(side))throw std::invalid_argument("invalid cell size");
        for(auto b:budgets_)if(b.radius<0||b.radius>32||!b.maxBytesPerCell)
            throw std::invalid_argument("invalid cell budget");
    }
    StreamCell locate(math::Vec3 position,Channel channel)const{
        auto index=[&](double p){
            double n=std::floor(p/side_);
            if(!(n>=-2.e9&&n<=2.e9))throw std::invalid_argument("out of region grid");
            return int(n);
        };
        return {index(position.x),index(position.z),channel};
    }
    const Inventory& live()const{return live_;}
    std::size_t loads()const{return loads_;}
    std::size_t evictions()const{return evictions_;}
    std::size_t stale()const{return stale_;}
    bool update(math::Vec3 focus,std::uint64_t revision,Loader load,bool wait=false){
        auto centre=locate(focus,Channel::Display);
        auto needed=[&](StreamCell c){
            const auto r=budgets_[std::size_t(c.channel)].radius;
            return std::abs(std::int64_t(c.x)-centre.x)<=r&&std::abs(std::int64_t(c.z)-centre.z)<=r;
        };
        for(auto it=live_.begin();it!=live_.end();){
            if(revision_==revision&&needed(it->first))++it;
            else{it=live_.erase(it);++evictions_;}
        }
        revision_=revision;
        for(;;){
            if(pending_.valid()){
                if(!wait&&pending_.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return false;
                auto batch=pending_.get();
                for(auto& [c,t]:batch.result){
                    if(batch.revision==revision&&needed(c)){live_.emplace(c,std::move(t));++loads_;}
                    else ++stale_;
                }
            }
            std::vector<StreamCell> missing;
            for(std::size_t i=0;i<budgets_.size();++i){
                int r=budgets_[i].radius;
                for(int x=-r;x<=r;++x)for(int z=-r;z<=r;++z){
                    StreamCell c{centre.x+x,centre.z+z,Channel(i)};
                    if(!live_.contains(c))missing.push_back(c);
                }
            }
            if(missing.empty())return true;
            pending_=std::async(std::launch::async,[missing=std::move(missing),revision,load,budgets=budgets_]{
                Pending batch{revision,{}};
                for(StreamCell c:missing){
                    auto t=load(c);
                    if(!t||t->bytes()>budgets[std::size_t(c.channel)].maxBytesPerCell)
                        throw std::runtime_error("region cell exceeded budget");
                    batch.result.emplace(c,std::move(t));
                }
                return batch;
            });
            if(!wait)return false;
        }
    }
};
}
