#pragma once
#include "World/Atlas.hpp"
#include <array>
#include <memory>

namespace ge::world::space {
// MJT1 uses south-to-north rows. All heights are in the local DEM datum.
// One simulation thread owns a stream. The worker only reads immutable input.
class TerrainStream {
public:
    static constexpr int cells=128, stride=8, pitch=cells+1;
    static constexpr std::size_t tile_bytes=pitch*pitch*sizeof(std::int16_t);
    struct Tile { int x{},y{}; bool operator==(const Tile&)const=default; };
    struct Grid { double x{},y{}; };
    struct Layout {
        int columns{},rows{};
        double south{},west{},dx{},dy{};
        Geodetic location(Grid p)const{return {south+p.y*dy,west+p.x*dx,0.};}
        std::optional<Grid> grid(double latitude,double longitude)const;
        Tile tile(Grid p)const;
        // Local survey projection shared by rendering and camera collision.
        std::array<double,2> cell_metres()const;
    };
    struct Stats {
        std::size_t resident{},capacity{},in_flight{},reads{},prefetched{},used{},discarded{},faults{};
    };
    // Immutable snapshot of the cells around a prepared anchor. Sampling a
    // shoe or wheel must not move the streaming centre or issue any reads.
    class ContactPatch {
        friend class TerrainStream;
        std::array<std::int16_t,16> samples_{};
        Grid origin_{};
        double dx_{},dz_{},datum_{};
        int width_{},height_{};
        ContactPatch()=default;
    public:
        // East and south in metres. Height is relative to the anchor.
        std::optional<double> height(double east,double south)const;
    };
    ContactPatch contact_patch(Geodetic anchor)const;
    // Capacity includes the 3x3 physics neighbourhood and up to three forward tiles.
    explicit TerrainStream(std::filesystem::path mjt,std::size_t capacity=12);
    ~TerrainStream();
    TerrainStream(const TerrainStream&)=delete;
    TerrainStream& operator=(const TerrainStream&)=delete;
    const Layout& layout()const;
    Stats stats()const;
    bool resident(Tile key)const;
    // Publish a complete neighbourhood or keep the previous one on load failure.
    // Look-ahead reads are optional. drain() is for non-interactive replays.
    void focus(Geodetic point,double heading_deg);
    void drain();
    double coarse(Grid p)const;
    double detail(Tile tile,int x,int y)const;
    Ground ground(double latitude,double longitude);
    double camera_distance(Geodetic anchor,math::Vec3 from,math::Vec3 to,double clearance=.14);
private:
    struct Impl;
    std::unique_ptr<Impl> data_;
};
}
