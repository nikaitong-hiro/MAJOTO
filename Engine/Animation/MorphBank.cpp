#include "Animation/MorphBank.hpp"
#include <cmath>
#include <limits>
#include <stdexcept>

namespace ge::animation {
MorphBank::MorphBank(std::size_t vertices):count_(vertices){
    if(!count_||count_>std::numeric_limits<std::uint32_t>::max())
        throw std::invalid_argument("invalid morph mesh");
}
void MorphBank::append(std::span<const MorphDelta> channel){
    std::size_t first=0;
    for(auto& [index,p]:channel){
        if(index<first||index>=count_||!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z))
            throw std::invalid_argument("invalid morph stream");
        first=std::size_t(index)+1;
    }
    if(channel.size()>data_.max_size()-data_.size())throw std::length_error("morph data");
    ends_.reserve(ends_.size()+1);
    data_.insert(data_.end(),channel.begin(),channel.end());
    ends_.push_back(data_.size());
}
void MorphBank::accumulate(std::span<const double> weights,std::span<math::Vec3> deltas) const{
    if(weights.size()!=channels()||deltas.size()!=count_)
        throw std::invalid_argument("incompatible morph layout");
    for(auto w:weights)if(!(w>=-1.&&w<=1.))throw std::invalid_argument("invalid morph weight");
    std::size_t start=0;
    for(std::size_t i=0;i<channels();++i){
        const double w=weights[i];
        if(w!=0.)for(auto j=start;j<ends_[i];++j){
            const auto& [index,offset]=data_[j];
            deltas[index]=deltas[index]+offset*w;
        }
        start=ends_[i];
    }
}
}
