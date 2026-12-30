#pragma once
#include "RHI/Device.hpp"
#include "Assets/SceneIO.hpp"
#include "Physics/Lab.hpp"
#include "Animation/Rig.hpp"
#include "World/Flood.hpp"
#include "World/Isotopes.hpp"
namespace ge::render {
enum class Part { whole, edges, span, collision, barrier, water };
struct Geometry {
    std::vector<rhi::Vertex> vertices;
    std::vector<std::uint32_t> indices;
};
Geometry build(const scene::Record& object,const assets::Asset& material,Part part);
rhi::Image grain(unsigned seed);
Geometry lab_geometry(const physics::LabState& state);
Geometry isotope_geometry(const world::IsotopeLab&,world::Bench);
Geometry flood_landscape();
Geometry flood_solids(const world::Flood&);
Geometry flood_surface(const world::Flood&);
Geometry preview_geometry(bool sphere);
struct CharacterMesh {
    Geometry rest;
    std::vector<animation::Skin> weights;
    Geometry deform(const animation::Walker& walker) const;
};
CharacterMesh ranger();
Geometry capsule_geometry(const animation::Capsule& capsule);
}
