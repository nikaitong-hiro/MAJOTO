#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <stdexcept>
#include <utility>

namespace ge::physics {
// Sparse permanent displacement, SI. A node owns one cell area. Height is
// loose material minus permanent collapse, relative to the undeformed bed.
// Triangles follow the terrain renderer's low-x/low-z to high-x/high-z diagonal.
class SoilBed {
public:
    static constexpr int perMetre=8,span=8,side=span*perMetre;
    static constexpr double dx=1./perMetre,area=dx*dx;
    struct Soil { double limit,yieldPa,softness,displace; };
    struct Pass {
        double x,z,cs,sn; // right axis, horizontal plane
        double loadN,metres,shear; // integrated over a single tick
    };
    struct Node {
        float sunk{},loose{};
        double delta()const{return double(loose)-sunk;}
    };
    struct Ledger {
        double excavated{},deposited{},compacted{},lifted{},returned{};
        double entrained{},sedimented{}; // cumulative m^3, includes reworked banks
    };
    using Key=std::pair<int,int>;
    struct Tile {
        std::array<Node,side*side> cells{};
        std::uint64_t revision{};
    };
private:
    std::map<Key,Tile> tiles;
    Ledger total{};
    std::uint64_t serial{};
    static int block(int i){return i>=0?i/side:-1-(-(i+1))/side;}
    static int at(int i,int j){return (j-block(j)*side)*side+i-block(i)*side;}
    Node& modify(int i,int j){
        auto& tile=tiles[{block(i),block(j)}];
        tile.revision=++serial;
        return tile.cells[at(i,j)];
    }
public:
    const auto& blocks()const{return tiles;}
    const Ledger& volume()const{return total;}
    std::uint64_t revision()const{return serial;}
    Node node(int i,int j)const{
        auto found=tiles.find({block(i),block(j)});
        return found==tiles.end()?Node{}:found->second.cells[at(i,j)];
    }
    static double interpolate(double u,double v,double a,double b,double c,double d){
        return u<v?a*(1.-v)+b*(v-u)+c*u:a*(1.-u)+c*v+d*(u-v);
    }
    double height(double x,double z)const{
        if(tiles.empty())return 0.;
        if(!(std::abs(x)<1.e7&&std::abs(z)<1.e7))throw std::out_of_range("invalid terrain coordinate");
        const double u=x*perMetre,v=z*perMetre;
        int i=int(std::floor(u)),j=int(std::floor(v));
        return interpolate(u-i,v-j,node(i,j).delta(),node(i,j+1).delta(),
            node(i+1,j+1).delta(),node(i+1,j).delta());
    }
    double netVolume()const{
        double sum=0.;
        for(const auto& entry:tiles)for(auto& c:entry.second.cells)sum+=c.delta();
        return sum*area;
    }
    // One moving patch. No soil creep at rest. The footprint reduces the bed
    // towards a depth cap and moves a bounded part of the removed volume
    // sideways. A later pass can compress material already on the shoulder.
    void press(const Soil& medium,const Pass& p,double pickup=0.){
        if(!(pickup>=0.)||!std::isfinite(pickup))throw std::invalid_argument("invalid transfer");
        if(!(medium.limit>=0.&&medium.limit<=1.&&medium.softness>=0.&&medium.yieldPa>=0.
            &&medium.displace>=0.&&medium.displace<=1.&&p.loadN>=0.&&p.metres>=0.&&p.shear>=0.
            &&std::abs(p.x)<1.e7&&std::abs(p.z)<1.e7&&std::abs(p.cs*p.cs+p.sn*p.sn-1.)<1.e-5)
            ||!std::isfinite(medium.yieldPa+medium.softness+p.loadN+p.metres+p.shear))
            throw std::invalid_argument("invalid soil contact");
        if(!medium.limit||!medium.softness||!p.loadN||!(p.metres+p.shear>0.))return;
        constexpr double width=.56,length=.80;
        const double pressure=p.loadN/(width*length);
        if(pressure<=medium.yieldPa)return;
        const double exposure=(p.metres+.32*p.shear)*medium.softness*
            std::min(2.5,(pressure-medium.yieldPa)/70000.);
        int cx=int(std::round(p.x*perMetre)),cz=int(std::round(p.z*perMetre));
        struct Edge {int x,z;double w;};
        std::array<Edge,169> edges;
        int count=0;
        double removed=0.,weight=0.;
        for(int j=cz-6;j<=cz+6;j++)for(int i=cx-6;i<=cx+6;i++){
            const double x=i*dx-p.x,z=j*dx-p.z;
            const double along=std::abs(-x*p.sn+z*p.cs);
            if(along>=.44)continue;
            const double across=std::abs(x*p.cs+z*p.sn);
            const auto fall=[](double v){double a=std::clamp(v,0.,1.);return a*a*(3.-2.*a);};
            const double w=fall((.44-along)/.18);
            if(across<.32){
                const double strain=exposure*w*fall((.32-across)/.135);
                const auto prior=node(i,j);
                const double amount=std::max(0.,medium.limit-prior.sunk)*(1.-std::exp(-strain));
                const double fill=prior.loose*(1.-std::exp(-3.*strain));
                Node after{float(prior.sunk+amount),float(prior.loose-fill)};
                const double loss=prior.delta()-after.delta();
                if(loss>0.){modify(i,j)=after;removed+=loss;}
            }else if(across<.61){
                const double a=w*fall(1.-std::abs(across-.465)/.145);
                edges[count++]={i,j,a};weight+=a;
            }
        }
        if(!removed)return;
        double spread=0.;
        if(weight>0.&&medium.displace>0.)for(int k=0;k<count;k++){
            auto [i,j,w]=edges[k];
            const auto prior=node(i,j);
            // Round each deposit toward the old level, independently of
            // traversal order, so opposing banks remain mirror symmetric.
            const double share=medium.displace*removed*(w/weight);
            float fill=float(std::min(.095,prior.loose+share));
            if(double(fill)-prior.loose>share)fill=std::nextafter(fill,prior.loose);
            if(fill>prior.loose){
                spread+=double(fill)-prior.loose;
                modify(i,j).loose=fill;
            }
        }
        total.excavated+=removed*area;
        total.deposited+=spread*area;
        const double available=(removed-spread)*area;
        const double carried=std::min(pickup,available*.25);
        total.lifted+=carried;
        total.compacted+=available-carried;
    }
    // First take loose soil, then allow abrasion of the disturbed substrate.
    // Transfer the representable difference only. Round downward, including
    // at the depth cap, to avoid fabricating fines at sub-float rates.
    double entrain(int i,int j,double volume,double floorLimit){
        if(!(volume>=0.&&floorLimit>=0.&&floorLimit<=1.&&std::isfinite(volume)))
            throw std::invalid_argument("invalid entrainment request");
        if(!volume)return 0.;
        const auto old=node(i,j);
        auto next=old;
        auto h=volume/area;
        next.loose=float(std::max(0.,double(old.loose)-h));
        if(double(old.loose)-next.loose>h)next.loose=std::nextafter(next.loose,old.loose);
        h-=(double(old.loose)-next.loose);
        if(h>0.&&old.sunk<floorLimit){
            next.sunk=float(std::min(floorLimit,old.sunk+h));
            if(double(next.sunk)-old.sunk>h)next.sunk=std::nextafter(next.sunk,old.sunk);
        }
        const auto v=(old.delta()-next.delta())*area;
        if(v<=0.||v>volume)return 0.;
        modify(i,j)=next;total.entrained+=v;
        return v;
    }
    // Material is returned at the closest sample. Keep the unaccepted
    // remainder with the caller when the bank is saturated or locked.
    double settle(double x,double z,double volume,bool sediment=false){
        if(!(std::abs(x)<1.e7&&std::abs(z)<1.e7&&volume>=0.)||!std::isfinite(volume))
            throw std::invalid_argument("invalid soil deposit");
        if(!volume)return 0.;
        const int i=int(std::round(x*perMetre)),j=int(std::round(z*perMetre));
        const auto prev=node(i,j);
        float h=float(std::min(.095,double(prev.loose)+volume/area));
        if((double(h)-prev.loose)*area>volume)h=std::nextafter(h,prev.loose);
        if(h<=prev.loose)return 0.;
        modify(i,j).loose=h;
        double received=(double(h)-prev.loose)*area;
        if(sediment)total.sedimented+=received;
        else total.returned+=received;
        return received;
    }
};
}
