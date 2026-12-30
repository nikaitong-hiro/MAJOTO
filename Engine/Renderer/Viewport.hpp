#pragma once
#include "Renderer/Geometry.hpp"
#include <map>
namespace ge::render {
struct Camera {
    math::Vec3 target{-.55,3.75,0};
    double yaw=-.31,pitch=.261,radius=23.2,fov=.78;
    math::Vec3 position() const;
    void input(const platform::Input& keys,double dt);
};
Camera isotope_camera(world::Bench);
struct Frame {
    Camera camera{};
    unsigned width=1600,height=900;
    bool collision=false,shadows=true,broken=false,capture=false,vsync=true;
    double time{},roll{};
    enum class Light { day, backlight, wet } light=Light::day;
    float exposure=.88f;
    bool aa=true,water=true,road_closed=false;
    scene::Id preview{};
    std::optional<animation::Walker> walker;
};
class Viewport {
    rhi::Device& gpu_;
    rhi::PipelinePtr sky_,scene_,shadow_,wire_,water_,post_;
    rhi::TexturePtr texture_;
    using Key=std::pair<scene::Kind,Part>;
    std::map<std::pair<Key,scene::Id>,rhi::MeshPtr> meshes_;
    size_t triangles_{};
    rhi::MeshPtr lab_mesh_;
    std::optional<world::IsotopeState> isotope_state_;
    world::Bench bench_{};
    rhi::MeshPtr gorge_,works_,flow_;
    bool flood_active_=false;
    std::uint64_t flood_revision_{};
    rhi::MeshPtr sphere_,stage_;
    CharacterMesh ranger_;
    rhi::MeshPtr character_,capsule_;
    std::map<scene::Id,assets::Asset> materials_;
    scene::Id warned_{};
public:
    Viewport(rhi::Device&,const assets::Package&);
    rhi::Image render(const scene::Snapshot&,const Frame&);
    rhi::Image lab(const physics::LabState&,const Frame&);
    rhi::Image isotopes(const world::IsotopeLab&,world::Bench,Frame);
    rhi::Image flood(const world::Flood&,Frame);
    void update_materials(const assets::Package&);
    size_t triangles() const{return triangles_;}
};
} // namespace ge::render
