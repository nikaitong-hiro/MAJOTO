#pragma once
#include "Scene/World.hpp"
#include "Logic/Flow.hpp"
#include <filesystem>
#include <future>
namespace ge::assets {
struct Surface {
    double roughness=.7,metallic=0;
    bool operator==(const Surface&) const=default;
};
struct Asset {
    scene::Id id{},parent{};
    unsigned version{},color{},seed{};
    std::string name;
    Surface surface{};
};
struct Package {
    scene::Snapshot scene;
    std::vector<Asset> assets;
    logic::Graph flow=logic::Graph::bridge();
    unsigned light=0;
    bool bridge_header=false;
    std::string cpp() const;
    const Asset& asset(scene::Id id) const;
    void validate() const;
};
Package parse(std::string_view source);
std::string serialize(const Package& package);
Package import_source(const std::filesystem::path& file);
std::vector<std::byte> cook(const Package& package);
Package unpack(std::span<const std::byte> data);
std::future<Package> load_async(std::filesystem::path file);
}
