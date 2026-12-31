#include "Physics/Modules.hpp"
#include <iostream>
using namespace ge::modules;
static void check(bool v){if(!v)throw std::runtime_error("bad policy");}
int main(){
    Ids all;
    for(auto d:catalog){
        check(!d.revision.empty()&&!d.test.empty()&&!d.tiers.empty()&&all.emplace(d.id).second);
        parse(d.optional);
    }
    check(all.size()==24&&describe("freeassembly").test=="Physics.FreeAssembly"&&describe("flowbox").test=="Physics.FlowBox"&&describe("flight").schema==9);
    check(describe("gasflow").test=="Physics.GasFlow"&&describe("gasflow").tiers=="2,3");
    Package tracks{{"trackenergy"},{},{},{"trackenergy"}};
    Settings local;
    local.set(Level::region,"trackenergy",Choice::off);
    check(resolve(tracks,local).enabled.empty());
    local.set(Level::device,"trackenergy",Choice::on);
    check(resolve(tracks,local).enabled==tracks.compiled);
    tracks.excluded=tracks.compiled;
    try{resolve(tracks,local);return 5;}catch(const std::invalid_argument& e){
        check(std::string_view(e.what()).find("device -> trackenergy")!=std::string_view::npos);
    }
    Package volume{{"gasvolume"},{"gasflow"},{"flowbox"},parse("gasflow,gasvolume")};
    check(resolve(volume,{}).enabled==parse("gasflow,gasvolume"));
    Settings focused;
    focused.set(Level::region,"gasvolume",Choice::off);
    check(resolve(volume,focused).enabled.empty());
    focused.set(Level::object,"gasvolume",Choice::on);
    check(resolve(volume,focused).enabled==volume.compiled);
    volume.excluded.emplace("gasflow");
    try{resolve(volume,focused);return 4;}catch(const std::invalid_argument& e){
        check(std::string_view(e.what()).find("object -> gasvolume -> gasflow")!=std::string_view::npos);
    }
    Package gas{{"gasflow"},{},{"flowbox"},{"gasflow"}};
    Settings gasPolicy;
    check(resolve(gas,gasPolicy).enabled==parse("gasflow"));
    gasPolicy.set(Level::region,"gasflow",Choice::off);
    check(resolve(gas,gasPolicy).enabled.empty());
    gasPolicy.set(Level::object,"gasflow",Choice::on);
    check(resolve(gas,gasPolicy).enabled==parse("gasflow"));
    gas.excluded.emplace("gasflow");gas.compiled.clear();
    try{resolve(gas,gasPolicy);return 3;}catch(const std::invalid_argument& e){
        check(std::string_view(e.what()).find("object -> gasflow")!=std::string_view::npos);
    }
    const auto bay=resolve({{"orbital"},{},{"flight","liquid"},all},{});
    check(bay.enabled==parse("orbital,space,substance,electric,thermal"));
    Settings device;device.set(Level::device,"orbital",Choice::off);
    check(resolve({{"orbital"},{},{},all},device).enabled.empty());
    const auto facility=resolve({{"liquid"},{},{"reaction"},all},{});
    check(facility.enabled==parse("liquid,electric,thermal,substance"));
    Settings facilityScope;
    facilityScope.set(Level::object,"liquid",Choice::off);
    check(resolve({{"liquid"},{},{},all},facilityScope).enabled.empty());
    for(auto d:catalog)check(resolve({{Id(d.id)},{},{},all},{}).has(d.id));
    Package p{{"weather","sound"},{"flight","electric","rf"},{},all};
    auto both=resolve(p,{});
    check(both.reasons.at("flight").size()==2&&both.enabled.size()==5);
    Settings s;
    s.set(Level::scene,"flight",Choice::off);
    auto retained=resolve(p,s);
    check(retained.has("flight")&&!retained.requests.contains("flight"));
    s.set(Level::scene,"weather",Choice::off);
    check(resolve(p,s).enabled==parse("flight,sound"));
    s.set(Level::region,"weather",Choice::on);
    s.set(Level::object,"ac",Choice::on);
    s.set(Level::device,"thermal",Choice::on);
    auto a=resolve(p,s);
    check(a.enabled.size()==7&&a.origins.at("weather")==Level::region&&a.origins.at("sound")==Level::project);
    s.set(Level::device,"thermal",Choice::inherit);
    auto b=resolve(p,s);
    check(!b.has("thermal")&&b.has("ac")&&a.has("thermal")&&!both.has("ac"));
    p.excluded={"rf"};
    try{resolve(p,s);return 1;}catch(const std::invalid_argument& e){
        check(std::string_view(e.what()).find("region -> weather -> rf")!=std::string_view::npos);
    }
    p.excluded.clear();p.compiled.erase("ac");
    try{resolve(p,s);return 2;}catch(const std::invalid_argument& e){
        check(std::string_view(e.what()).find("object -> ac")!=std::string_view::npos);
    }
    auto actual=package();auto resolved=resolve(actual,{},{"flight"});
    check(actual.compiled==resolved.enabled);
    std::cout<<resolved.report(actual)<<"PASS five layers, shared dependencies, hard cuts and build agreement\n";
}
