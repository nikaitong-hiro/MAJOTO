#pragma once
#include "Renderer/ChartLayer.hpp"
#include "World/TerrainStream.hpp"
#include "World/SurfaceWalk.hpp"
#include <map>

namespace ge::render {
// Position relative to the prepared geodetic anchor. Inverse-Z numerator must
// agree with the projection of the rest of the opaque geometry in the frame.
struct TerrainCamera {
    struct Shoe { math::Vec3 centre{}; double clearance{}; };
    math::Vec3 eye{},right{1,0,0},up{0,1,0},forward{0,0,-1};
    double tan_x=1.,tan_y=.58,depth=.09;
    std::array<float,12> shadow{};
    bool receive_shadow=false;
    std::array<Shoe,2> shoes{};
    bool shoe_shadows=false;
};
struct TerrainDrawStats { unsigned triangles{},batches{}; };
// Camera measured in metres above the survey datum. The map itself is never scaled vertically.
struct TerrainView {
    world::space::WalkState walker;
    unsigned width{},height{};
    double lift{};
    bool hud=true,capture=false,vsync=true;
};
class TerrainViewRenderer {
    using Stream=world::space::TerrainStream;
    Stream& surface_;
    rhi::Device& gpu_;
    platform::ChartFont font_;
    rhi::TexturePtr atlas_;
    rhi::PipelinePtr pipeline_;
    rhi::MeshPtr sky_,coarse_;
    std::map<int,rhi::MeshPtr> near_;
    struct Cover { rhi::MeshPtr mesh; unsigned triangles{}; };
    std::map<std::pair<int,int>,Cover> cover_;
    Cover grow(int x,int z)const;
    void ground_cover();
    std::vector<float> light_;
    int width_{},height_{},center_=-1;
    double dx_{},dz_{},sky_visibility_=1.;
    math::Vec3 sun_{},anchor_{};
    math::Vec3 local(Stream::Grid g,double height)const;
    rhi::MeshPtr grid(int tile);
    void update(Stream::Tile center);
    rhi::MeshPtr chart(const TerrainView&,Stream::Tile tile);
public:
    TerrainViewRenderer(Stream&,rhi::Device&,rhi::Bytes vs={},rhi::Bytes ps={});
    [[nodiscard]] math::Vec3 daylight()const{return sun_;}
    [[nodiscard]] double sunlight()const{return sky_visibility_;}
    // Upload before begin(). layer() then records into the caller's color/depth targets.
    Stream::Tile prepare(world::space::Geodetic anchor,double heading,bool synchronous=false);
    TerrainDrawStats layer(const TerrainCamera&);
    rhi::Image draw(const TerrainView&);
};
}
