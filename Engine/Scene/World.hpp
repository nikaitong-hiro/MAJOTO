#pragma once
#include "Core/Math.hpp"
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace ge::scene {
using Id=std::uint64_t;
using math::Vec3;
enum class Kind : unsigned { valley, bridge, boulder, sign, fragment, pier };
struct Entity {
    std::uint32_t slot{},generation{};
    std::uint64_t registry{};
    bool operator==(const Entity&) const=default;
};
struct Transform { Vec3 position{}, size{1,1,1}; double yaw{}; };
struct Body { Vec3 velocity{}; double mass{},strength{}; };
struct Record {
    Id id{};
    Kind kind{};
    std::string name;
    Transform transform;
    Body body;
    Id asset{}, target{};
};
struct Snapshot {
    std::vector<Record> objects;
    std::uint64_t revision{};
    const Record& get(Id id) const;
};
enum class FieldType { scalar, vector3, reference, asset };
struct Field {
    unsigned component,id;
    std::string_view name, units;
    FieldType type;
    double min,max,initial;
    bool editable;
    unsigned version=2;
};
std::span<const Field> schema();
std::string_view label(Kind kind);
void validate(const Record& r);
class World {
    struct Slot { Id id{}; unsigned generation=1; Kind kind{}; std::string name; Id asset{},target{}; };
    std::uint64_t registry_,revision_{};
    std::unordered_map<Id,unsigned> ids_;
    std::vector<Slot> slots_;
    std::vector<unsigned> free_;
    std::vector<Transform> transforms_;
    std::vector<Body> bodies_;
public:
    World();
    World(World&&) noexcept=default;
    World& operator=(World&&) noexcept=default;
    explicit World(const Snapshot& source);
    Entity spawn(const Record& r);
    void erase(Entity e);
    bool valid(Entity e) const;
    Entity find(Id id) const;
    Record read(Entity e) const;
    void set(Entity e,Transform transform,Body body);
    Snapshot commit() const;
};
} // namespace ge::scene
