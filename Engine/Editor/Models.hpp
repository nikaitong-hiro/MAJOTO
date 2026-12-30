#pragma once
#include "Editor/Review.hpp"
#include <array>
#include <functional>
namespace ge::editor::ai {
enum class Task : unsigned {scene,code,material,debug};
enum class Protocol {chat,text};
struct Service {
    std::string url,model;
    Protocol protocol=Protocol::chat;
    std::string token="-";
    bool operator==(const Service&) const=default;
};
struct Scope {
    std::string path,type;
    bool operator==(const Scope&) const=default;
};
struct Grant {
    std::string project;
    Service recipient;
    Scope directory;
};
struct Part {
    std::string body;
    std::vector<Scope> sources;
    static Part derive(std::string body,Scope scope,std::span<const Part> parents);
};
struct Request {
    Task task{};
    std::string project;
    std::vector<Part> parts;
    bool airport{};
};
struct Check {
    std::vector<Scope> missing;
    bool allowed() const{return missing.empty();}
};
struct Result {
    std::string body;
    double milliseconds{};
};
using Transport=std::function<Result(const Service&,std::string_view)>;
class Router {
    std::array<std::optional<Service>,4> routes_;
    std::vector<Grant> grants_;
public:
    static Router load(const std::filesystem::path& file,const std::filesystem::path& source);
    const Service& service(Task task) const;
    bool configured(Task task) const{return routes_.at(unsigned(task)).has_value();}
    void route(Task task,Service service);
    void grant(Grant grant);
    void revoke(){grants_.clear();}
    void disconnect(){revoke();routes_={};}
    Check inspect(const Request& request) const;
    Result send(const Request& request,const Transport& transport,
        const std::function<bool(const Service&,const Check&)>& once={}) const;
};
std::string project_id(const std::filesystem::path& source);
Request begin(Task task,std::string project,std::string instruction,const assets::Package& data);
Request collaborate(const Request& scene,const Proposal& candidate);
Proposal decode(Task task,std::string_view text);
Result http(const Service& target,std::string_view input);
}
