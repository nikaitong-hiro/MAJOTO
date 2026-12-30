#pragma once
#include "Editor/Models.hpp"
#include "Logic/Numerics.hpp"
#include "Platform/Window.hpp"
#include <deque>
#include <array>
#include <string>
#include <future>

namespace ge::airport {
namespace ai=editor::ai;
namespace fs=std::filesystem;
using Id=scene::Id;
inline constexpr Id west=3601,east=3602,radar=1256,console=3600;
inline constexpr std::array<Id,4> tree{west,east,console,radar};
struct Record {
    Id id{},parent{};
    int value{},range{},tilt{}; // lamp percent (-1 inherits), contact state, or gain step / NM / degrees
    bool active=true;
    bool operator==(const Record&)const=default;
};
struct Layout {
    int standard=75;
    std::array<Record,4> objects{{
        {west,console,-1},{east,console,95},{console,0,1},{radar,0,0,20,0}
    }};
    const Record& at(Id id)const;
    Record& at(Id id);
    int level(Id id,bool reversed=false) const;
    void check()const;
    bool operator==(const Layout&)const=default;
};
std::string source(const Layout&);
Layout decode(std::string_view text);
std::vector<std::byte> cook(const Layout&);
Layout unpack(std::span<const std::byte>);
Layout read(const fs::path&,bool packed);
void store(const fs::path&,const Layout&,bool packed);
struct Ticket {
    uint64_t revision{},serial{};
    Id id{};
    ai::Request request;
};
struct Review {
    Ticket ticket;
    Layout next;
    bool power{};
};
class Document {
    Layout current_,saved_;
    std::vector<Layout> history_;
    size_t cursor_{};
    uint64_t revision_{},serial_{};
    std::optional<Review> preview_;
    void invalidate();
public:
    const Layout& layout()const{return current_;}
    const auto& preview()const{return preview_;}
    bool dirty()const{return current_!=saved_;}
    bool canUndo()const{return cursor_!=0;}
    bool canRedo()const{return cursor_<history_.size();}
    uint64_t revision()const{return revision_;}
    void open(const Layout&);
    void save(const fs::path&);
    void commit(const Layout&);
    bool undo();
    bool redo();
    Ticket ask(Id,const std::string& project);
    bool receive(const Ticket&,std::string_view response);
    void reject(){invalidate();}
    bool accept(bool devicePermission);
};
struct Sample {
    double port{},starboard{},wx{},total{},energy{};
    bool operator==(const Sample&)const=default;
};
class Meter {
    num::Graph graph_;
public:
    std::deque<Sample> curve;
    Meter();
    void step(const Layout&,bool reversed,double radarW);
    uint64_t ticks()const{return graph_.state().tick;}
};
}
