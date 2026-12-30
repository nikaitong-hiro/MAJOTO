#pragma once
#include "World/Valley.hpp"
#include "Assets/SceneIO.hpp"
#include <memory>
namespace ge::editor {
class Review;
enum class Mode { edit,play,paused };
class Document {
    struct Change {
        scene::Record before,after;
        scene::Id material{};
        assets::Surface previous{},current{};
        std::optional<std::pair<logic::Graph,logic::Graph>> graphs;
        std::shared_ptr<const std::pair<assets::Package,assets::Package>> batch;
    };
    assets::Package package_;
    std::vector<Change> history_;
    std::size_t cursor_{};
    std::uint64_t epoch_{};
    std::string saved_;
    scene::Id selected_{};
    Mode mode_{Mode::edit};
    std::unique_ptr<world::Valley> runtime_;
    void replace(const scene::Record& item);
    void surface(scene::Id asset,assets::Surface value);
    void require_edit() const;
    void restore(assets::Package candidate);
    void commit(assets::Package candidate);
    friend class Review;
public:
    explicit Document(assets::Package package);
    const assets::Package& package() const{return package_;}
    std::uint64_t epoch() const{return epoch_;}
    void lighting(unsigned preset);
    const scene::Record& selected() const{return package_.scene.get(selected_);}
    void select(scene::Id id);
    void change(scene::Record item);
    void change_surface(assets::Surface value);
    void change_flow(logic::Graph flow);
    bool can_undo() const {return cursor_ && mode_==Mode::edit;}
    bool can_redo() const {return cursor_<history_.size() && mode_==Mode::edit;}
    bool dirty() const;
    void undo();
    void redo();
    void save(const std::filesystem::path& path);
    void publish(const std::filesystem::path& path) const;
    Mode mode() const{return mode_;}
    void play_pause();
    void reset();
    void update(double seconds);
    const world::Valley* runtime() const{return runtime_.get();}
    scene::Snapshot snapshot() const;
};
}
