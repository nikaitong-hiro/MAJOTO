#pragma once
#include "Editor/Document.hpp"
namespace ge::editor {
// Models propose values only. Dependency groups, write permissions, IDs and paths belong to the editor.
struct Proposal {
    std::optional<unsigned> light;
    bool replace_bridge=false;
    std::optional<unsigned> threshold;
    std::optional<double> roughness;
    bool together=false;
};
class Review {
    Document& doc_;
    std::uint64_t base_;
    Proposal pending_;
    bool open_=false,seen_=false;
    assets::Package stage() const;
public:
    Review(Document& doc,Proposal proposal);
    Review(const Review&)=delete;
    Review& operator=(const Review&)=delete;
    bool open() const{return open_;}
    bool stale() const{return base_!=doc_.epoch();}
    const Proposal& changes() const{return pending_;}
    assets::Package preview();
    void reject(){open_=false;}
    void approve();
};
}
