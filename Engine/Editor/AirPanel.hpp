#pragma once
#include "Editor/Airport.hpp"
#include "World/StepClock.hpp"
namespace ge::airport {
fs::path workspace();
enum class Tool {
    none,westBank,eastBank,station,device,lower,raise,inherit,defaultDown,defaultUp,
    toggle,rangeDown,rangeUp,tiltDown,tiltUp,undo,redo,save,pack,load,play,advance,
    switchPower,demo,allow,deny,graph,exportLog,online,disconnect
};
struct Mark {
    enum class Kind{box,line,text};
    Kind kind{};
    double x{},y{},a{},b{},size{};
    unsigned color{};
    std::wstring label;
    Tool action{};
};
struct Panel {
    static constexpr double width=1536.,height=864.;
    Document doc;
    fs::path file,package;
    Id chosen=west;
    bool paused=true,reversed{},awaitingReload{},rehearsal{},editable=true;
    bool graphVisible{};
    Meter meter;
    struct Profile {Id id;uint64_t revision,step,elapsed,owed;double watts;};
    std::deque<Profile> timings;
    world::StepClock clock;
    std::wstring status=L"选择对象调整参数   /   F  测试开关";
    std::vector<Mark> marks;
    struct Pending {Ticket ticket;std::future<ai::Result> reply;};
    std::optional<Pending> pending;
    ai::Router router;
    explicit Panel(fs::path path,bool edit=true,bool blank=false);
    void action(Tool);
    void input(const platform::Input&,unsigned w,unsigned h);
    void update(uint64_t ns,double radarW);
    void draw(bool diagram);
    void request(const ai::Transport&);
    void poll();
    Tool hit(double x,double y)const;
    void reset();
private:
    bool single_{};
    double lastW_{};
    void apply(Tool);
};
}
