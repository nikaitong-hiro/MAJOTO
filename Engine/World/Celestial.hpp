#pragma once
#include "Core/Math.hpp"
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ge::world::space {
inline constexpr double earth_semimajor_m=6378137.;
inline constexpr double earth_inverse_flattening=298.257223563;
inline constexpr double earth_semiminor_m=earth_semimajor_m*(1.-1./earth_inverse_flattening);
inline constexpr double earth_sidereal_seconds=86164.0905;
inline constexpr double astronomical_unit_m=149597870700.;

struct Geodetic {
    double latitude_deg{},longitude_deg{},height_m{};
};

// Height is measured along the ellipsoid normal. ECEF north is +Z.
math::Vec3 to_ecef(Geodetic location);
Geodetic from_ecef(math::Vec3 point);

// The local MAJOTO axes are +X east, +Y up, and +Z south.
class SurfaceFrame {
    math::Vec3 origin_,east_,up_,south_;
    double sphere_radius_{};
public:
    explicit SurfaceFrame(Geodetic origin);
    static SurfaceFrame sphere(Geodetic origin,double radius);
    double sphere_radius() const{return sphere_radius_;}
    [[nodiscard]] math::Vec3 origin_ecef() const{return origin_;}
    [[nodiscard]] math::Vec3 offset_ecef(math::Vec3 local) const;
    [[nodiscard]] math::Vec3 to_ecef(math::Vec3 local) const;
    [[nodiscard]] math::Vec3 to_local(math::Vec3 point) const;
    [[nodiscard]] math::WorldPosition world_position(math::Vec3 local) const;
};

// Negative periods rotate retrograde. A zero period keeps the initial orientation.
math::Vec3 fixed_to_inertial(math::Vec3 point,double seconds,
    double rotation_period=earth_sidereal_seconds,double obliquity_deg=0);
math::Vec3 inertial_to_fixed(math::Vec3 point,double seconds,
    double rotation_period=earth_sidereal_seconds,double obliquity_deg=0);

using BodyId=std::size_t;
inline constexpr BodyId no_parent=static_cast<BodyId>(-1);

struct Body {
    std::string name;
    BodyId parent=no_parent;
    double radius_m{},orbit_radius_m{},orbit_period_s{},rotation_period_s{};
    double orbit_phase_deg{},inclination_deg{},obliquity_deg{};
};

class Catalog {
    std::vector<Body> bodies_;
public:
    BodyId add(Body body);
    [[nodiscard]] std::optional<BodyId> find(std::string_view name) const;
    [[nodiscard]] const Body& at(BodyId id) const{return bodies_.at(id);}
    [[nodiscard]] std::size_t size() const{return bodies_.size();}
    [[nodiscard]] math::WorldPosition center(BodyId id,double seconds) const;
    [[nodiscard]] SurfaceFrame surface(BodyId id,Geodetic point) const;
    [[nodiscard]] math::WorldPosition position(BodyId id,math::Vec3 fixed,double seconds) const;
    [[nodiscard]] math::Vec3 relative(BodyId id,math::Vec3 fixed,double seconds,const math::WorldPosition& camera) const;
    [[nodiscard]] math::WorldPosition surface_position(BodyId id,const SurfaceFrame&,math::Vec3 local,double seconds) const;
};

[[nodiscard]] Catalog solar_system();
}
