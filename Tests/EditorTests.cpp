#include "Test.hpp"
#include "Editor/Document.hpp"
#include "Platform/Platform.hpp"
using namespace ge;
using namespace ge::editor;
namespace {
auto sample(){return assets::import_source(GE_SOURCE "/Content/ValleyBridge.ge");}
}
TEST(editor,undo_branch_and_validation){
    Document d(sample());
    CHECK(d.selected().id==200 && !d.dirty());
    auto bridge=d.selected();
    bridge.body.strength=0;
    test::throws<std::invalid_argument>([&]{ d.change(bridge); });
    CHECK(!d.dirty() && !d.can_undo());
    bridge.body.strength=18000;
    d.change(bridge);d.undo();CHECK(!d.dirty() && d.can_redo());
    d.redo();CHECK(d.selected().body.strength==18000);
    d.undo();d.select(500);
    auto pier=d.selected();pier.transform.position.x+=1;
    d.change(pier);CHECK(!d.can_redo() && d.dirty());
    d.undo();CHECK(!d.dirty());
}
TEST(editor,material_transactions){
    Document d(sample());
    auto old=d.package().asset(12).surface;
    d.change_surface({.19,.9});
    CHECK(assets::unpack(cook(d.package())).asset(12).surface==assets::Surface{.19,.9});
    test::throws<std::invalid_argument>([&]{d.change_surface({-.1,0});});
    d.undo();CHECK(!d.dirty() && d.package().asset(12).surface==old);
    d.redo();CHECK(d.dirty() && d.package().asset(12).surface.metallic==.9);
}
TEST(editor,play_pause_and_discard){
    Document d(sample());
    auto original=serialize(d.package());
    d.play_pause();d.update(.5);d.play_pause();d.update(.8);
    CHECK(d.runtime()->step()==60 && !d.runtime()->damaged());
    test::throws<std::logic_error>([&]{ d.change(d.selected()); });
    d.play_pause();d.update(.2);
    CHECK(d.runtime()->damaged() && d.runtime()->alerts()==1);
    d.reset();
    CHECK(d.mode()==Mode::edit && !d.runtime() && serialize(d.package())==original && !d.dirty());
}
TEST(editor,edit_save_publish_play){
    Document d(sample());
    d.select(500);auto r=d.selected();
    r.transform.position.x+=.75;d.change(r);
    d.select(200);r=d.selected();r.body.strength=18000;d.change(r);
    d.save("test-document.ge");d.publish("test-document.gpk");
    auto game=assets::load_async("test-document.gpk").get();
    CHECK(serialize(game)==serialize(assets::import_source("test-document.ge")));
    d.play_pause();CHECK(d.snapshot().get(500).transform.position==game.scene.get(500).transform.position);
    d.update(1); CHECK(!d.runtime()->damaged());
    d.reset();d.undo();CHECK(d.dirty() && d.selected().body.strength==8500);
    CHECK(d.snapshot().get(500).transform.position==game.scene.get(500).transform.position);
    std::filesystem::remove("test-document.ge");std::filesystem::remove("test-document.gpk");
}
