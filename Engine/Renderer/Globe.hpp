#pragma once
#include "RHI/Device.hpp"
#include "World/Atlas.hpp"
#include "Platform/ChartFont.hpp"
namespace ge::render {
struct Survey {
    unsigned width=1600,height=900;
    double latitude=27.,longitude=104.,altitude=15.e6,seconds{};
    world::space::BodyId body=3;
    bool grid=false,clouds=true,lights=false,roads=true,capture=false,hud=true;
};
struct Visibility {unsigned lines{},segments{},sites{};};
class Globe {
    const world::space::EarthAtlas& atlas_;
    const world::space::Catalog& system_;
    rhi::Device& gpu_;
    rhi::Draw background_;
    rhi::MeshPtr layer_;
    std::optional<platform::ChartFont> font_;
    rhi::TexturePtr type_;
    rhi::MeshPtr labels_;
    std::vector<std::wstring> names_;
    Survey last_{};
    bool cached_=false;
    Visibility visible_{};
public:
    Globe(const world::space::EarthAtlas&,const world::space::Catalog&,rhi::Device&);
    rhi::Image draw(const Survey&);
    Visibility visible() const{return visible_;}
};
}
