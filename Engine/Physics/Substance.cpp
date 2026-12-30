#include "Substance.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace ge::physics::matter {
namespace {
constexpr Material water{"water","UMD-Phys117-Quiz6;USGS-WaterDensity","K,kg/m3,J/kg/K,J/kg",1,
                          243.15,353.15,273.15,1000.,2090.,4186.,334000.};
void require(bool ok){if(!ok)throw std::invalid_argument("water property outside catalog domain");}
constexpr std::int64_t maxMg=1000000000000LL;
}
const Material& lookup(std::string_view name,unsigned version){
    require(name==water.id&&version==water.revision);
    return water;
}
Water Water::at(std::int64_t mg,double k,double fraction){
    require(mg>=0&&mg<=maxMg&&k>=water.minK&&k<=water.maxK&&fraction>=0.&&fraction<=1.);
    const auto delta=k-water.meltK;
    const double h=delta<0.?delta*water.cpSolid:delta>0.?water.latent+delta*water.cpLiquid:fraction*water.latent;
    return {mg,double(mg)*1.e-6*h};
}
Phase Water::state()const{
    require(mg>=0&&mg<=maxMg&&std::isfinite(enthalpyJ));
    if(!mg){require(enthalpyJ==0.);return {water.meltK,0.,0.};}
    const double h=enthalpyJ/kg();
    const double delta=h<0.?h/water.cpSolid:std::max(0.,h-water.latent)/water.cpLiquid;
    const double k=water.meltK+delta;
    require(k>=water.minK-1.e-9&&k<=water.maxK+1.e-9);
    const double liquid=kg()*std::clamp(h/water.latent,0.,1.);
    return {k,kg()-liquid,liquid};
}
void Water::admit(Water parcel){
    state();parcel.state();
    Water next{mg+parcel.mg,enthalpyJ+parcel.enthalpyJ};
    next.state();*this=next;
}
Water Water::withdraw(std::int64_t amount){
    state();require(amount>=0&&amount<=mg);
    if(amount==mg)return std::exchange(*this,{});
    Water out{amount,enthalpyJ*(double(amount)/double(mg))};
    Water next{mg-amount,enthalpyJ-out.enthalpyJ};
    next.state();out.state();*this=next;return out;
}
void Water::heat(double joules){
    state();Water next{mg,enthalpyJ+joules};next.state();*this=next;
}
mechanics::BodyMass Water::cylinder(double dry,double r,double height)const{
    state();
    require(dry>0.&&dry<1.e6&&r>.001&&r<1.e3&&height>.001&&height<1.e3);
    constexpr double pi=3.141592653589793;
    const double h=kg()/(water.density*pi*r*r);
    require(h<=height+1.e-9);
    const double total=dry+kg();
    // Vertical cylinders. Approximate shell as uniform, apply the parallel
    // axis term for the moving centroid of the liquid column.
    const double offset=(height-h)*.5;
    const double across=(dry*(3*r*r+height*height)+kg()*(3*r*r+h*h))/12.+dry*kg()/total*offset*offset;
    return {total,{across,.5*total*r*r,across}};
}
}
