#pragma once
#include "World/Celestial.hpp"
#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace ge::world {
enum class Layer { Terrain, City, Roads, Water, Buildings, Vegetation, Weather, Count };
enum class Update { Sync, Merge, Independent };
using Id=std::uint64_t;
struct Feature {
    Id id{};
    Layer layer{};
    math::Vec3 point{};
    double radius{},value{};
    bool operator==(const Feature&)const=default;
};
struct DataFrame {
    Id dataset{},heightDatum{},windModel{};
    space::Geodetic anchor{};
};
struct LayerData {
    Id revision{};
    Update mode=Update::Merge;
    std::map<Id,Feature> base;
};
using Layers=std::array<LayerData,std::size_t(Layer::Count)>;

// Stable IDs are unique across all layers. Erasure shadows future revisions.
class Region {
    struct Change {Feature feature;bool removed{};};
    struct Alarm {Id subject,due;double value;};
    DataFrame frame_;
    Layers layers_;
    std::map<Id,Change> changes_;
    std::map<Id,Alarm> alarms_;
    Id tick_{},lastEvent_{},completed_{};
    void validate()const;
public:
    explicit Region(DataFrame frame,Layers layers);
    const DataFrame& frame()const{return frame_;}
    const Layers& layers()const{return layers_;}
    const Feature* find(Id id)const;
    std::vector<Feature> features()const;
    void put(Feature f);
    void erase(Id id);
    // A complete incoming layer replaces the preceding source snapshot atomically.
    void ingest(Layer layer,Id revision,std::vector<Feature> source);
    Id schedule(Id subject,Id due,double value);
    std::vector<Id> advance(Id to);
    Id now()const{return tick_;}
    Id completed()const{return completed_;}
    std::string save()const;
    static Region load(std::string_view bytes,const DataFrame& expected);
};
}
