#include "World/Celestial.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <utility>

namespace ge::world::space {
namespace {
using math::Vec3;
using math::WorldPosition;
constexpr double pi=std::numbers::pi_v<double>;
constexpr double deg=pi/180.;
constexpr double flattening=1./earth_inverse_flattening;
constexpr double eccentricity_squared=flattening*(2.-flattening);
constexpr double minimum_height_m=-1000000.;
constexpr double day=86400.;

bool finite(Vec3 v){return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);}

double longitude(double value){
    const double wrapped=std::remainder(value,360.);
    return wrapped==180.?-180.:wrapped;
}

double cosine_latitude(double latitude_deg){return std::abs(latitude_deg)==90.?0.:std::cos(latitude_deg*deg);}

double spin_phase(double seconds,double period){
    return period==0?0.:(std::remainder(seconds,period)/period)*(2.*pi);
}

Vec3 rotate_x(Vec3 p,double angle){
    const double c=std::cos(angle),s=std::sin(angle);
    return {p.x,c*p.y-s*p.z,s*p.y+c*p.z};
}

Vec3 rotate_z(Vec3 p,double angle){
    const double c=std::cos(angle),s=std::sin(angle);
    return {c*p.x-s*p.y,s*p.x+c*p.y,p.z};
}

void validate_rotation(Vec3 point,double seconds,double period,double tilt){
    if(!finite(point) || !std::isfinite(seconds) || !std::isfinite(period) || !std::isfinite(tilt))
        throw std::invalid_argument("invalid celestial rotation");
}

WorldPosition translated(WorldPosition origin,Vec3 offset){
    const auto split=WorldPosition{}.moved(offset);
    for(std::size_t axis=0;axis<origin.cell.size();++axis){
        const auto delta=split.cell[axis];
        using Limits=std::numeric_limits<std::int64_t>;
        if((delta>0 && origin.cell[axis]>Limits::max()-delta) ||
           (delta<0 && origin.cell[axis]<Limits::min()-delta))
            throw std::overflow_error("celestial world cell overflow");
        origin.cell[axis]+=delta;
    }
    return origin.moved(split.local);
}
}

Vec3 to_ecef(Geodetic location){
    if(!std::isfinite(location.latitude_deg) || std::abs(location.latitude_deg)>90. ||
       !std::isfinite(location.longitude_deg) || !std::isfinite(location.height_m) || location.height_m<minimum_height_m)
        throw std::invalid_argument("invalid WGS84 coordinate");
    const double phi=location.latitude_deg*deg,lambda=longitude(location.longitude_deg)*deg;
    const double sin_phi=std::sin(phi),cos_phi=cosine_latitude(location.latitude_deg);
    const double normal=earth_semimajor_m/std::sqrt(1.-eccentricity_squared*sin_phi*sin_phi);
    const double radius=(normal+location.height_m)*cos_phi;
    return {radius*std::cos(lambda),radius*std::sin(lambda),
        (normal*(1.-eccentricity_squared)+location.height_m)*sin_phi};
}

Geodetic from_ecef(Vec3 point){
    if(!finite(point)) throw std::invalid_argument("invalid ECEF coordinate");
    const double p=std::hypot(point.x,point.y),radius=std::hypot(p,point.z);
    if(!std::isfinite(radius) || radius<earth_semiminor_m+minimum_height_m-1.e-8)
        throw std::invalid_argument("ECEF coordinate is outside the supported height range");
    if(p==0) return {std::copysign(90.,point.z),0.,std::max(minimum_height_m,std::abs(point.z)-earth_semiminor_m)};

    double phi=std::atan2(point.z,p);
    for(int step=0;step<12;++step){
        const double sine=std::sin(phi);
        const double normal=earth_semimajor_m/std::sqrt(1.-eccentricity_squared*sine*sine);
        const double next=std::atan2(point.z+eccentricity_squared*normal*sine,p);
        if(next==phi) break;
        phi=next;
    }
    const double sine=std::sin(phi),cosine=std::cos(phi);
    const double height=p*cosine+point.z*sine-earth_semimajor_m*std::sqrt(1.-eccentricity_squared*sine*sine);
    if(height<minimum_height_m-1.e-8 || !std::isfinite(height))
        throw std::invalid_argument("ECEF coordinate is outside the supported height range");
    return {phi/deg,longitude(std::atan2(point.y,point.x)/deg),std::max(minimum_height_m,height)};
}

SurfaceFrame::SurfaceFrame(Geodetic origin):origin_(space::to_ecef(origin)){
    const double phi=origin.latitude_deg*deg,lambda=longitude(origin.longitude_deg)*deg;
    const double sine=std::sin(phi),cosine=cosine_latitude(origin.latitude_deg);
    east_={-std::sin(lambda),std::cos(lambda),0.};
    up_={cosine*std::cos(lambda),cosine*std::sin(lambda),sine};
    south_=math::cross(east_,up_);
}

SurfaceFrame SurfaceFrame::sphere(Geodetic origin,double radius){
    const double r=radius+origin.height_m;
    if(!std::isfinite(r) || radius<=0 || r<=0) throw std::invalid_argument("invalid planetary surface");
    origin.height_m=0;
    SurfaceFrame result(origin);
    result.sphere_radius_=radius;result.origin_=result.up_*r;
    return result;
}
SurfaceFrame Catalog::surface(BodyId id,Geodetic point) const{
    auto& body=at(id);
    if(body.name=="Earth" && body.radius_m==earth_semimajor_m)return SurfaceFrame(point);
    return SurfaceFrame::sphere(point,body.radius_m);
}
Vec3 SurfaceFrame::offset_ecef(Vec3 local) const{
    if(!finite(local)) throw std::invalid_argument("invalid local surface coordinate");
    const auto offset=east_*local.x+up_*local.y+south_*local.z;
    if(!finite(offset)) throw std::overflow_error("surface coordinate overflow");
    return offset;
}

Vec3 SurfaceFrame::to_ecef(Vec3 local) const{
    const auto point=origin_+offset_ecef(local);
    if(!finite(point)) throw std::overflow_error("ECEF coordinate overflow");
    return point;
}

Vec3 SurfaceFrame::to_local(Vec3 point) const{
    if(!finite(point)) throw std::invalid_argument("invalid ECEF coordinate");
    const auto offset=point-origin_;
    const Vec3 local{math::dot(offset,east_),math::dot(offset,up_),math::dot(offset,south_)};
    if(!finite(local)) throw std::overflow_error("local surface coordinate overflow");
    return local;
}

WorldPosition SurfaceFrame::world_position(Vec3 local) const{
    return translated(WorldPosition{}.moved(origin_),offset_ecef(local));
}

Vec3 fixed_to_inertial(Vec3 point,double seconds,double rotation_period,double obliquity_deg){
    validate_rotation(point,seconds,rotation_period,obliquity_deg);
    const auto rotated=rotate_x(rotate_z(point,spin_phase(seconds,rotation_period)),longitude(obliquity_deg)*deg);
    if(!finite(rotated)) throw std::overflow_error("celestial rotation overflow");
    return rotated;
}

Vec3 inertial_to_fixed(Vec3 point,double seconds,double rotation_period,double obliquity_deg){
    validate_rotation(point,seconds,rotation_period,obliquity_deg);
    const auto rotated=rotate_z(rotate_x(point,-longitude(obliquity_deg)*deg),-spin_phase(seconds,rotation_period));
    if(!finite(rotated)) throw std::overflow_error("celestial rotation overflow");
    return rotated;
}

BodyId Catalog::add(Body body){
    const bool root=bodies_.empty();
    const bool orbit=root?body.parent==no_parent && body.orbit_radius_m==0 && body.orbit_period_s==0:
        body.parent<bodies_.size() && body.orbit_radius_m>0 && body.orbit_period_s>0;
    if(body.name.empty() || find(body.name) || !orbit || !(body.radius_m>0) || !std::isfinite(body.radius_m) ||
       !std::isfinite(body.orbit_radius_m) || !std::isfinite(body.orbit_period_s) || !std::isfinite(body.rotation_period_s) ||
       !std::isfinite(body.orbit_phase_deg) || !std::isfinite(body.inclination_deg) || !std::isfinite(body.obliquity_deg))
        throw std::invalid_argument("invalid celestial body");
    bodies_.push_back(std::move(body));
    return bodies_.size()-1;
}

std::optional<BodyId> Catalog::find(std::string_view name) const{
    for(BodyId id=0;id<bodies_.size();++id) if(bodies_[id].name==name) return id;
    return std::nullopt;
}

WorldPosition Catalog::center(BodyId id,double seconds) const{
    if(!std::isfinite(seconds)) throw std::invalid_argument("invalid celestial time");
    WorldPosition result;
    for(const Body* body=&at(id);body->parent!=no_parent;body=&at(body->parent)){
        const double phase=longitude(body->orbit_phase_deg)*deg+spin_phase(seconds,body->orbit_period_s);
        const Vec3 offset{body->orbit_radius_m*std::cos(phase),body->orbit_radius_m*std::sin(phase),0.};
        result=translated(result,rotate_x(offset,longitude(body->inclination_deg)*deg));
    }
    return result;
}

WorldPosition Catalog::position(BodyId id,Vec3 fixed,double seconds) const{
    const auto& body=at(id);
    return translated(center(id,seconds),fixed_to_inertial(fixed,seconds,body.rotation_period_s,body.obliquity_deg));
}

Vec3 Catalog::relative(BodyId id,Vec3 fixed,double seconds,const WorldPosition& camera) const{
    return position(id,fixed,seconds).relative_to(camera);
}

WorldPosition Catalog::surface_position(BodyId id,const SurfaceFrame& surface,Vec3 local,double seconds) const{
    const auto& body=at(id);
    const double radius=(body.name=="Earth" && body.radius_m==earth_semimajor_m)?0.:body.radius_m;
    if(surface.sphere_radius()!=radius) throw std::invalid_argument("surface frame belongs to another body shape");
    return translated(position(id,surface.origin_ecef(),seconds),
        fixed_to_inertial(surface.offset_ecef(local),seconds,body.rotation_period_s,body.obliquity_deg));
}

Catalog solar_system(){
    Catalog system;
    const auto sun=system.add({"Sun",no_parent,695700000.,0.,0.,25.4*day,0.,0.,7.25});
    system.add({"Mercury",sun,2439700.,.38709927*astronomical_unit_m,87.969*day,58.6462*day,252.25,7.005,.034});
    system.add({"Venus",sun,6051800.,.72333566*astronomical_unit_m,224.701*day,-243.018*day,181.98,3.395,2.64});
    const auto earth=system.add({"Earth",sun,earth_semimajor_m,1.00000261*astronomical_unit_m,365.256*day,
        earth_sidereal_seconds,100.46,0.,23.44});
    system.add({"Mars",sun,3389500.,1.52371034*astronomical_unit_m,686.980*day,1.02595676*day,-4.55,1.850,25.19});
    system.add({"Jupiter",sun,69911000.,5.20288700*astronomical_unit_m,4332.589*day,.41354*day,34.40,1.304,3.13});
    system.add({"Saturn",sun,58232000.,9.53667594*astronomical_unit_m,10759.22*day,.444*day,49.95,2.486,26.73});
    system.add({"Uranus",sun,25362000.,19.18916464*astronomical_unit_m,30685.4*day,-.71833*day,313.24,.773,82.23});
    system.add({"Neptune",sun,24622000.,30.06992276*astronomical_unit_m,60189.*day,.67125*day,-55.12,1.770,28.32});
    const double lunar_period=27.3217*day;
    system.add({"Moon",earth,1737400.,384400000.,lunar_period,lunar_period,218.3,5.145,5.145});
    return system;
}
}
