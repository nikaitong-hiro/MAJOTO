#include "Editor/Models.hpp"
#include <algorithm>
#include <cctype>
#include <charconv>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace ge::editor::ai {
namespace {
void require(bool ok,const char* why){if(!ok) throw std::invalid_argument(why);}
bool identifier(std::string_view s){
    return !s.empty() && s.size()<=128 && s.find_first_not_of(
        "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz_-.")==std::string_view::npos
        && s!="." && s!=".." && s.back()!='.';
}
void check_scope(const Scope& tag){
    require(identifier(tag.type) && tag.type!="secret" && tag.type!="credential","invalid data type");
    std::string_view path=tag.path;
    require(!path.empty() && path.size()<256 && !path.ends_with('/'),"invalid data path");
    while(!path.empty()){
        auto slash=path.find('/');
        require(identifier(path.substr(0,slash)),"invalid path component");
        if(slash==path.npos) break;
        path.remove_prefix(slash+1);
    }
}
void check_service(const Service& target){
    auto& s=target.url;
    bool https=s.starts_with("https://");
    require(https || s.starts_with("http://127.0.0.1:"),"HTTPS or numeric loopback required");
    auto start=https?8u:7u;
    auto slash=s.find('/',start);
    require(slash!=s.npos && slash>start && s.size()<=384,"endpoint must have a path");
    auto host=s.substr(start,slash-start);
    auto colon=host.find(':');
    require(identifier(host.substr(0,colon)) && !host.starts_with('.') && host.find("..")==host.npos,"invalid host");
    if(colon!=host.npos){
        auto port=host.substr(colon+1);
        require(port.size()<=5 && !port.empty() && port.find_first_not_of("0123456789")==s.npos &&
            std::stoi(port)>0 && std::stoi(port)<65536,"invalid port");
    }
    require(s.substr(slash).find_first_not_of("/-_~.abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789")==s.npos &&
        s.find("..",slash)==s.npos,"invalid endpoint path");
    require(!target.model.empty() && target.model.size()<=128 &&
        target.model.find_first_not_of("0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz_-.!/:")==s.npos,"bad model identifier");
    require(target.token=="-" || (https && identifier(target.token) && target.token.starts_with("GE_AI_")),"use GE_AI_ token environment variables over HTTPS");
}
void check_content(const std::string& input){
    require(!input.empty() && input.size()<=8192 && input.find('\0')==input.npos,"invalid content size");
    auto lower=input;
    for(char& c:lower) c=char(std::tolower(static_cast<unsigned char>(c)));
    for(auto marker:{"authorization:","bearer ","api_key","apikey","api-key","password","access_token","sk-","private key","cookie:","密钥","密码"})
        require(lower.find(marker)==lower.npos,"credential-like input blocked");
}
void append(std::vector<Scope>& tags,const Scope& tag){
    if(std::find(tags.begin(),tags.end(),tag)==tags.end()) tags.push_back(tag);
}
Task parse_task(const std::string& name){
    if(name=="scene") return Task::scene;
    if(name=="code") return Task::code;
    if(name=="material") return Task::material;
    if(name=="debug") return Task::debug;
    throw std::invalid_argument("unknown task");
}
std::string instruction(Task task){
    switch(task){
    case Task::scene:return "Return only one command: LIGHT 0 for daylight, LIGHT 1 for backlight, LIGHT 2 for wet, or REPLACE for a reinforced bridge. No punctuation.";
    case Task::code:return "Propose the bridgeLimitNs C++ constant. Return only LIMIT followed by one integer from 1000 to 50000, e.g. LIMIT 18000.";
    case Task::material:return "Return only ROUGHNESS followed by a number from 0.08 to 1 for the bridge surface.";
    case Task::debug:return "Explain the bridge behavior briefly in the user's language. Suggestions only. No actions.";
    }
    throw std::invalid_argument("unsupported task");
}
}
Part Part::derive(std::string body,Scope scope,std::span<const Part> parents){
    Part result{std::move(body),{scope}};
    for(auto& parent:parents){
        require(!parent.sources.empty(),"unlabelled parent");
        for(auto& tag:parent.sources) append(result.sources,tag);
    }
    return result;
}
std::string project_id(const std::filesystem::path& source){
    auto path=std::filesystem::weakly_canonical(std::filesystem::absolute(source)).generic_u8string();
    return {reinterpret_cast<const char*>(path.data()),path.size()};
}
Router Router::load(const std::filesystem::path& file,const std::filesystem::path& source){
    std::ifstream stream(file);require(bool(stream),"cannot open model configuration");
    std::string line,project;
    Router router;
    while(std::getline(stream,line)){
        require(line.size()<=2048,"bad configuration line");
        std::istringstream in(line);std::string op;
        if(!(in>>op) || op.starts_with('#')) continue;
        if(op=="project"){
            require(project.empty() && (in>>std::quoted(project)) && project==project_id(source),"project file mismatch");
        }else{
            require(!project.empty(),"project required");
            std::string task,protocol;
            Service provider;
            require(bool(in>>task>>protocol>>provider.url>>provider.model>>provider.token),"invalid provider");
            require(protocol=="chat" || protocol=="text","invalid protocol");
            provider.protocol=protocol=="text"?Protocol::text:Protocol::chat;
            auto key=parse_task(task);
            if(op=="route"){
                require(!router.configured(key),"duplicate route");
                router.route(key,provider);
            }else if(op=="allow"){
                Scope scope;
                require((in>>scope.path>>scope.type) && router.service(key)==provider,"allow must name the exact route");
                router.grant({project,provider,scope});
            }else throw std::invalid_argument("invalid provider directive");
        }
        std::string rest;require(!(in>>rest),"unexpected configuration field");
    }
    require(stream.eof() && !project.empty(),"incomplete model configuration");
    return router;
}
const Service& Router::service(Task task) const{
    auto& target=routes_.at(unsigned(task));
    if(!target) throw std::logic_error("route offline");
    return *target;
}
void Router::route(Task task,Service target){
    check_service(target);routes_.at(unsigned(task))=std::move(target);
}
void Router::grant(Grant grant){
    require(!grant.project.empty(),"missing grant project");
    check_service(grant.recipient);check_scope(grant.directory);
    grants_.push_back(std::move(grant));
}
Check Router::inspect(const Request& request) const{
    auto& target=service(request.task);
    require(!request.project.empty() && !request.parts.empty() && request.parts.size()<=32,"incomplete request");
    Check report;
    for(auto& part:request.parts){
        check_content(part.body);
        require(!part.sources.empty(),"unlabelled input");
        for(auto& tag:part.sources){
            check_scope(tag);
            bool ok=std::any_of(grants_.begin(),grants_.end(),[&](const Grant& g){
                return g.project==request.project && target==g.recipient && g.directory.type==tag.type &&
                    (tag.path==g.directory.path || tag.path.starts_with(g.directory.path+"/"));
            });
            if(!ok) append(report.missing,tag);
        }
    }
    return report;
}
Result Router::send(const Request& request,const Transport& transport,
                    const std::function<bool(const Service&,const Check&)>& once) const{
    // Freeze input before asking. The only transport call happens after all parts pass the same policy.
    auto frozen=request;
    auto target=service(frozen.task);
    auto review=inspect(frozen);
    if(!review.allowed() && (!once || !once(target,review))) throw std::logic_error("request withheld");
    if(target!=service(frozen.task) || inspect(frozen).missing!=review.missing)
        throw std::logic_error("authorization changed");
    std::string input=frozen.airport?
        "Suggest an airport exercise setting within the supplied bounds. Output exactly SET id integer. For linked lights you may append POWER 0 or POWER 1 for their shared switch.":
        instruction(frozen.task);
    for(auto& part:frozen.parts) input+="\n"+part.body;
    require(input.size()<=32768,"request too large");
    return transport(target,input);
}
Request begin(Task task,std::string project,std::string prompt,const assets::Package& data){
    Request req{task,std::move(project),{{std::move(prompt),{{"Input/Command","prompt"}}}}};
    auto& bridge=data.scene.get(physics::initial(data.scene).bridge.id);
    if(task==Task::code)
        req.parts.push_back({"inline constexpr double bridgeLimitNs = "+std::to_string(bridge.body.strength)+";",{{"Code/BridgePolicy.hpp","cpp"},{"Scene/Bridge","properties"}}});
    else if(task==Task::material)
        req.parts.push_back({"roughness="+std::to_string(data.asset(bridge.asset).surface.roughness),{{"Materials/Deck","surface"}}});
    else
        req.parts.push_back({"bridge="+std::to_string(bridge.id)+" limit_Ns="+std::to_string(bridge.body.strength)+
            " light="+std::to_string(data.light),{{"Scene/Bridge","properties"}}});
    return req;
}
Request collaborate(const Request& scene,const Proposal& candidate){
    require(scene.task==Task::scene && candidate.replace_bridge,"invalid handoff");
    auto req=scene;
    req.task=Task::code;
    req.parts.push_back(Part::derive("Reinforced deck requested. Target declaration: inline constexpr double bridgeLimitNs",
        {"Derived/Scene","summary"},scene.parts));
    req.parts.back().sources.push_back({"Code/BridgePolicy.hpp","cpp"});
    return req;
}
Proposal decode(Task task,std::string_view text){
    std::istringstream in{std::string(text)};std::string op,extra;
    in>>op;
    Proposal p;
    if(task==Task::scene && op=="REPLACE") p.replace_bridge=true;
    else if(task==Task::scene && op=="LIGHT"){
        unsigned v=0;require((in>>v) && v<=2,"invalid lighting");p.light=v;
    }else if(task==Task::code && op=="LIMIT"){
        unsigned v=0;require((in>>v) && v>=1000 && v<=50000,"invalid policy");p.threshold=v;
    }else if(task==Task::material && op=="ROUGHNESS"){
        double v=0;require((in>>v) && v>=.08 && v<=1,"invalid roughness");p.roughness=v;
    }else throw std::invalid_argument("unrecognized suggestion");
    require(!(in>>extra),"only a single typed command is accepted");
    return p;
}
}
