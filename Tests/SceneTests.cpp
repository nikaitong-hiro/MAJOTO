#include "Test.hpp"
#include "Assets/SceneIO.hpp"
#include "Platform/Platform.hpp"
#include <unordered_set>
using namespace ge;
using namespace ge::assets;
using namespace ge::scene;
namespace {
Package sample(){return import_source(GE_SOURCE "/Content/ValleyBridge.ge");}
}
TEST(scene,schema_and_stable_ids){
    std::unordered_set<unsigned> ids;
    for(auto& f:schema()) CHECK(f.component && f.version && ids.insert(f.id).second);
    auto p=sample();
    auto text=serialize(p);
    auto copy=parse(text);
    CHECK(serialize(copy)==text);
    CHECK(copy.scene.get(300).target==200);
    CHECK(copy.asset(copy.scene.get(300).asset).name=="Granite");
    CHECK(copy.asset(14).parent==12);
}
TEST(scene,generations_and_pending_reference){
    World w(sample().scene);
    Entity old=w.find(200);
    auto bridge=w.read(old);
    w.erase(old);
    CHECK(!w.valid(w.find(w.read(w.find(300)).target)));
    auto other=bridge;other.id=201;
    Entity replacement=w.spawn(other);
    CHECK(replacement.slot==old.slot && replacement.generation!=old.generation && !w.valid(old));
    test::throws<std::out_of_range>([&]{w.read(old);});
    w.spawn(bridge);
    CHECK(w.read(w.find(w.read(w.find(300)).target)).id==200);
}
TEST(scene,cooked_and_play_isolation){
    auto reading=load_async(platform::executable_directory()/"Content/ValleyBridge.gpk");
    Package source=sample(),bin=reading.get();
    CHECK(serialize(source)==serialize(bin));
    World preview(source.scene),play(preview.commit()),game(bin.scene);
    CHECK(!game.valid(preview.find(300)));
    auto rock=play.read(play.find(300));
    auto saved=play.commit();
    rock.transform.position.x+=1;
    play.set(play.find(300),rock.transform,rock.body);
    CHECK(preview.commit().get(300).transform.position==game.commit().get(300).transform.position);
    CHECK(saved.get(300).transform.position!=play.commit().get(300).transform.position);
    source.scene=play.commit();
    CHECK(unpack(cook(source)).scene.get(300).transform.position==rock.transform.position);
}
TEST(scene,version_upgrade_and_diagnostics){
    auto p=import_source(GE_SOURCE "/Tests/Data/Legacy.ge");
    CHECK(p.scene.get(300).transform.yaw==0 && p.scene.get(300).body.velocity.x==15);
    CHECK(serialize(p).starts_with("GE_SCENE 5"));
    CHECK(p.assets[0].surface==Surface{});
    CHECK(parse(serialize(p)).scene.get(300).target==200);
    for(auto src:{"GE_SCENE 99\n","GE_SCENE 2\nentity 2 Nonexistent\n","GE_SCENE 2\nentity -1\n"}){
        try { parse(src); CHECK(false); }catch(const std::invalid_argument& e){CHECK(std::string_view(e.what()).find("line ")!=std::string_view::npos);}
    }
}
TEST(scene,corruption_and_dependencies){
    auto p=sample();
    auto data=cook(p);
    for(size_t n=0;n<data.size();++n)
        test::throws<std::invalid_argument>([&]{unpack(std::span(data).first(n));});
    data[30]^=std::byte{0x1};
    test::throws<std::invalid_argument>([&]{unpack(data);});
    p.assets[0].parent=14;
    test::throws<std::invalid_argument>([&]{cook(p);});
    p.assets[0].parent=333;
    test::throws<std::invalid_argument>([&]{cook(p);});
    p=sample();p.scene.objects[0].target=999;
    test::throws<std::invalid_argument>([&]{cook(p);});
    p=sample();p.scene.objects[0].transform.size.x=-1;
    test::throws<std::invalid_argument>([&]{cook(p);});
}
