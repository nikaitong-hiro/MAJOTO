#pragma once
#include "World/Celestial.hpp"
#include <filesystem>
#include <span>

namespace ge::world::space {
struct City {
    Geodetic location;
    unsigned population{};
    std::string name,zh;
};
struct Ground { double meters{};bool land{}; };
struct Strip {
    std::size_t start,count;
    math::Vec3 center;
    double radius{};
};
class EarthAtlas {
    std::vector<std::int16_t> heights_;
    std::vector<std::byte> mask_;
    std::vector<City> cities_;
    std::vector<math::Vec3> vertices_;
    std::vector<Strip> roads_;
public:
    static constexpr int cols=4320,rows=2160;
    explicit EarthAtlas(const std::filesystem::path& content);
    [[nodiscard]] Ground sample(double latitude_deg,double longitude_deg) const;
    [[nodiscard]] std::span<const City> cities() const{return cities_;}
    [[nodiscard]] std::span<const Strip> roads() const{return roads_;}
    [[nodiscard]] std::span<const math::Vec3> road_points() const{return vertices_;}
    [[nodiscard]] std::size_t city_index(std::string_view name) const;
    [[nodiscard]] std::size_t nearest(Geodetic point) const;
    [[nodiscard]] bool land(int i) const{return (std::to_integer<int>(mask_[i/8])>>(i%8))&1;}
    [[nodiscard]] int height(int i) const{return heights_[i];}
};
}
