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
    check(all.size()==15);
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
