#pragma once
#include "Physics/Rigid.hpp"
#include "Animation/Rig.hpp"
#include "Logic/Flow.hpp"
#include <filesystem>
namespace ge::world {
using Rules=logic::Policy;
enum class CellStage { absent,preloaded,ready };
struct Cell {
    CellStage stage{};
    std::vector<scene::Id> owners;
    std::uint64_t revision{};
    bool collision_ready() const {return stage!=CellStage::absent;}
};
enum class Context { local,remote,offline };
struct Event {
    std::uint64_t tick{};
    scene::Id source{};
    double impulse{};
    Context context{};
};
class Valley {
    scene::Snapshot definition_;
    logic::Graph flow_;
    logic::Program program_;
    logic::Execution execution_;
    scene::World live_;
    physics::RigidSolver solver_;
    physics::State state_;
    std::array<Cell,2> cells_;
    std::uint64_t clock_{},step_{},handoffs_{};
    Event history_{};
    unsigned alarms_{};
    bool present_=false;
    bool route_closed_=false;
    int owner_{};
    double accumulator_{};
    double player_x_{},stride_{},blend_{};
    void synchronize();
    void tick(Context context);
    void validate() const;
    scene::Id fragment(unsigned i) const;
public:
    Rules rules;
    explicit Valley(const scene::Snapshot& source,Rules flags={},logic::Graph flow=logic::Graph::bridge());
    static constexpr unsigned hz=120;
    static constexpr double delta=1./hz;
    void preload();
    void enter();
    void leave();
    void advance(std::uint64_t ticks,bool offline=false);
    void update(double seconds);
    bool present() const{return present_;}
    bool traversable() const{return present_ && cells_[0].collision_ready() && cells_[1].collision_ready() && !route_closed_ && !state_.broken;}
    const logic::Execution& execution() const{return execution_;}
    bool route_closed() const{return route_closed_;}
    double walk(double from,double meters) const;
    void move_player(double meters,double seconds);
    animation::Walker player() const;
    bool damaged() const{return state_.broken;}
    unsigned alerts() const{return alarms_;}
    const physics::State& state() const{return state_;}
    const Cell& cell(int i) const{return cells_.at(i);}
    const Event& event() const{return history_;}
    std::uint64_t clock() const{return clock_;}
    std::uint64_t step() const{return step_;}
    int owner() const{return owner_;}
    std::uint64_t transfers() const{return handoffs_;}
    scene::Snapshot snapshot() const;
    std::string save() const;
    void restore(std::string_view text);
    void save_file(const std::filesystem::path& file) const;
    void load_file(const std::filesystem::path& file);
};
}
