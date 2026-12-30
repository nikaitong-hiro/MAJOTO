#pragma once
#include "Platform/Window.hpp"
#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace ge::rhi {
using Bytes=std::span<const std::byte>;
struct Vertex { float position[3], normal[3], tint[4], uv[2]; };
static_assert(sizeof(Vertex)==48);
struct Image {
    unsigned width{},height{};
    std::vector<std::uint8_t> rgba;
};
struct Stats {
    std::string adapter;
    std::uint64_t dedicated{},budget{},usage{},submitted{},completed{};
    bool debug{};
    unsigned samples=1;
    bool inlineRays=false;
    bool sampleRead=false; // HDR multisample loads supported at the actual sample count.
};
struct Timing {
    std::string pass;
    double gpu_ms{};
};
struct Profile {
    std::uint64_t serial{},target_bytes{},local_usage{},budget{};
    std::vector<Timing> timings;
};
struct Mesh { virtual ~Mesh()=default; };
struct Texture { virtual ~Texture()=default; };
// Slot 1 advances once per instance. Rows map a mesh position into local space.
struct Instance {
    std::array<float,4> x{1,0,0,0},y{0,1,0,0},z{0,0,1,0},tint{1,1,1,1};
};
static_assert(sizeof(Instance)==64);
struct InstanceBuffer { virtual ~InstanceBuffer()=default; };
using InstancePtr=std::shared_ptr<InstanceBuffer>;
enum class VertexLayout { mesh, instanced };
struct Pipeline { virtual ~Pipeline()=default; };
using MeshPtr=std::shared_ptr<Mesh>;
using TexturePtr=std::shared_ptr<Texture>;
// Keep the numeric values of previously supported formats stable.
enum class BlockFormat { bc4,bc5,bc7,bc1 };
// Slot 0 holds the base colour and slot 1 is reserved for the directional shadow.
using TextureLayers=std::array<TexturePtr,4>;
using PipelinePtr=std::shared_ptr<Pipeline>;
// silhouette draws indexed, depth-biased edges in scene or scene2x.
// Additive passes accumulate RGB * source alpha behind a depth test and keep depth and target alpha intact.
// Use additive on main/supersampled, scene_additive on scene/scene2x and world_additive on world/world2x.
enum class Pass { triangle, solid, lines, sky, shadow, opaque, water, post, masked_shadow, filtered_shadow, composite, silhouette,
                  sample_composite, ray_solid, ray_opaque, world, ray_world, additive, scene_additive, world_additive };
// Record filter_front followed by filter_back in the same frame. The latter
// can sample t7 for depth peeling. Both require Pass::filtered_shadow.
enum class ShadowLayer { sun, local, atlas, filter_front, filter_back };
// Applies to main, supersampled and HDR world passes. Shadows and portrait scenes retain forward depth.
enum class DepthOrder { forward, reversed };
// supersampled is a full-scene colour pass. Draw the background and all
// mutually occluding solids here. end_target() filters 2x per axis back into
// main colour. Native-resolution overlays use the independent main depth.
// scene2x renders sky/opaque to a double-width, double-height HDR buffer.
// Pass::post samples the latest completed scene or scene2x at t0. The caller
// chooses the reconstruction filter, including any meaning assigned to alpha.
// backdrop is an independent half-width, half-height HDR pass. Pass::composite
// samples this frame's scene or scene2x at t0, backdrop at t2 and a
// prefiltered one-eighth-resolution copy of the backdrop at t3.
// Pass::sample_composite exposes the same inputs with Texture2DMS<float4>
// at t0 instead of the resolved image. Requires Stats::sampleRead.
// Rendering reflections and supersampled geometry leaves both inputs intact.
// world/world2x share the corresponding HDR scene storage and post-processing
// interface. Use Pass::world or ray_world with the main view's depth convention.
// Ordinary scene/scene2x and shadow maps continue to use forward depth.
enum class Target { scene, reflection, supersampled, scene2x, backdrop, world, world2x };
struct Draw {
    PipelinePtr pipeline;
    MeshPtr mesh;
    TexturePtr texture;
    std::array<float,60> params{}; // view-projection, model, tint, eye, lighting, options, shadow transform
    std::uint32_t first_index{},index_count{}; // zero count draws the full remaining triangle range
    std::array<float,3> local_origin{}; // b1, shared by local shadow casters and receivers
    InstancePtr instances{};
    std::uint32_t first_instance{},instance_count{}; // explicit, nonempty range for an instanced layout
};
// Index span in a static mesh, with a row-major local-to-world affine transform.
struct RayInstance {
    MeshPtr mesh;
    unsigned first,count;
    std::array<float,12> transform;
};
struct Options {
    bool debug=false;
    std::string adapter_filter;
    DepthOrder main_depth=DepthOrder::forward;
    // Upper bound for color and depth (1, 2 or 4). Stats reports the negotiated count.
    unsigned samples=1;
    // Optional second forward-depth map sampled at t6. Its extent is independent of the swap chain.
    bool local_shadow=false;
    // Independent forward-depth atlas at t7, shared by up to four projectors.
    bool shadow_atlas=false;
    // Two colour filters (t8, t10) paired with depths (t7, t9). Implies shadow_atlas.
    bool transmission_atlas=false;
};
class Device {
public:
    virtual ~Device()=default;
    virtual Stats stats() const=0;
    virtual void resize(unsigned width,unsigned height)=0;
    virtual PipelinePtr pipeline(Pass pass,Bytes vs,Bytes ps,VertexLayout layout=VertexLayout::mesh)=0;
    virtual InstancePtr instances(std::span<const Instance> rows)=0;
    virtual MeshPtr mesh(std::span<const Vertex> vertices,std::span<const std::uint32_t> indices)=0;
    virtual MeshPtr stream(std::span<const Vertex> vertices,std::span<const std::uint32_t> indices)=0;
    virtual TexturePtr texture(const Image& image)=0;
    // May run on a worker alongside frame recording. Keep the device and input
    // alive until return. All textures are ready for sampling, in input order.
    virtual std::vector<TexturePtr> upload_rgba(std::span<const Image> images)=0;
    virtual TexturePtr texture_bc7(unsigned width,unsigned height,Bytes blocks)=0;
    virtual TexturePtr compressed(unsigned width,unsigned height,BlockFormat format,unsigned levels,Bytes blocks)=0;
    virtual TexturePtr material(const TexturePtr& base,const TextureLayers& layers)=0;
    virtual void begin(std::array<float,4> clear)=0;
    virtual void ray_scene(std::span<const RayInstance>){ }
    virtual void begin_target(Target target)=0;
    virtual void end_target()=0;
    virtual void begin_range(std::string_view name)=0;
    virtual void end_range()=0;
    virtual const Profile& last_profile() const=0;
    virtual void begin_shadow(ShadowLayer layer=ShadowLayer::sun)=0;
    virtual void end_shadow()=0;
    virtual void draw(const Draw& call)=0;
    virtual Image end(bool capture=false,bool vsync=true)=0;
    virtual void idle()=0;
    virtual void verify()=0;
};
std::unique_ptr<Device> create_d3d12(platform::Surface surface,const Options& options={});
}
