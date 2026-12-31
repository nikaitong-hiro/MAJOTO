#pragma once
#include "Core/Math.hpp"
#include <span>
#include <vector>
#include <cstdint>

namespace ge::physics {
// A rigid prop composed of multiple meshes in a shared rest space. Position
// denotes the centre of mass, not the origin of the art asset.
struct FreeAssembly {
    using V=math::Vec3;
    struct Frame {
        V x{1,0,0},y{0,1,0},z{0,0,1};
        V rotate(V v)const{return x*v.x+y*v.y+z*v.z;}
        V local(V v)const{return {dot(x,v),dot(y,v),dot(z,v)};}
    };
    struct Motion {
        Frame frame{};
        V position{},velocity{},angularMomentum{};
        unsigned quiet{};
        bool sleeping()const{return quiet>=48;}
    };
    struct Material {
        double gravity=9.81,friction=.54,restitution=.18;
        double airDrag=.035,angularDrag=.09;
    };
    // Plane y = floor + slopeX*x + slopeZ*z in the simulation frame.
    // An optional level support can be added on top of the plane.
    struct Floor {
        double floor{},slopeX{},slopeZ{};
        V deckCentre{},deckHalf{};
    };
    struct Report { double normalImpulse{},correction{};unsigned contacts{}; };
    V centre{},inertia{};
    double mass{};
    std::vector<V> support;
    // Proxy inertia uses the solid box of the core. All vertices (including
    // outriggers) contribute to directional contact samples.
    static FreeAssembly fit(std::span<const V> points,math::Bounds core,double mass);
    V omega(const Motion&)const;
    void spin(Motion&,V radiansPerSecond)const;
    void impulse(Motion&,V impulse,V relativePoint)const;
    Report step(Motion&,const Floor&,const Material&,double dt)const;
    static double clearance(V point,const Floor&);
};
}
