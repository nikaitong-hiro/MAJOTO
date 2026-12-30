#include "Renderer/Viewport.hpp"
#include "Renderer/Graph.hpp"
#include "Core/Diagnostics.hpp"
#include "Platform/Platform.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
namespace ge::render {
using namespace math;
using namespace rhi;
using namespace scene;
namespace {
auto shader(const char* name){return platform::read_file(platform::executable_directory()/"Shaders"/name);}
Mat4 look(Vec3 back){
    auto right=unit(cross({0,1,0},back)).value();
    auto top=cross(back,right);
    auto m=Mat4::identity();
    int r=0;
    for(auto v:{right,top,back}){
        m.m[r][0]=v.x;m.m[r][1]=v.y;m.m[r][2]=v.z;
        ++r;
    }
    return m;
}
void pack(Draw& d,int k,const Mat4& m,int rows=4) {
    for(int i=0;i<rows;++i) for(int j=0;j<4;++j) d.params[k+i*4+j]=float(m.m[i][j]);
}
}
Vec3 Camera::position() const{
    return target+Vec3{sin(yaw)*cos(pitch),sin(pitch),cos(yaw)*cos(pitch)}*radius;
}
void Camera::input(const platform::Input& keys,double dt){
    if(keys.pressed['R']) *this=Camera{};
    Vec3 right{cos(yaw),0,-sin(yaw)},back{sin(yaw),0,cos(yaw)};
    const double step=dt*radius*.55;
    target=target+right*((keys.held['D']-keys.held['A'])*step)+back*((keys.held['S']-keys.held['W'])*step);
    target.y+=(keys.held['E']-keys.held['Q'])*step;
    if(keys.secondary && keys.dragging) {
        target=target-right*(keys.dx*radius*.001);
        target.y+=keys.dy*radius*.001;
    }else{
        yaw-=keys.dx*.005;
        pitch=std::clamp(pitch+keys.dy*.005,-1.32,1.48);
    }
    radius=std::clamp(radius*std::exp(-.001*keys.wheel),1.1,140.);
}
void Viewport::update_materials(const assets::Package& p){
    materials_.clear();
    for(auto& a:p.assets) materials_.emplace(a.id,a);
    auto add=[&](const Record& o,Part part){
        auto key=std::make_pair(Key{o.kind,part},o.asset);
        if(meshes_.contains(key)) return;
        auto mesh=build(o,p.asset(o.asset),part);
        triangles_+=mesh.indices.size()/3;
        meshes_.emplace(key,gpu_.mesh(mesh.vertices,mesh.indices));
    };
    for(auto& o:p.scene.objects){
        if(o.kind==Kind::valley) add(o,Part::water);
        if(o.kind==Kind::bridge){
            add(o,Part::edges);add(o,Part::span);add(o,Part::barrier);
            auto piece=o;piece.kind=Kind::fragment;add(piece,Part::whole);
        }else add(o,Part::whole);
        if(o.kind==Kind::bridge || o.kind==Kind::boulder) add(o,Part::collision);
    }
}
Viewport::Viewport(Device& gpu,const assets::Package& p):gpu_(gpu){
    auto vs=shader("Scene.vs.dxil"),ps=shader("Scene.ps.dxil");
    sky_=gpu.pipeline(Pass::sky,shader("Sky.vs.dxil"),shader("Sky.ps.dxil"));
    scene_=gpu.pipeline(Pass::opaque,vs,ps);
    water_=gpu.pipeline(Pass::water,vs,ps);
    post_=gpu.pipeline(Pass::post,shader("Post.vs.dxil"),shader("Post.ps.dxil"));
    shadow_=gpu.pipeline(Pass::shadow,shader("Shadow.vs.dxil"),{});
    wire_=gpu.pipeline(Pass::lines,vs,ps);
    texture_=gpu.texture(grain(194));
    update_materials(p);
}
Image Viewport::flood(const world::Flood& simulation,Frame f){
    if(!gorge_){
        auto terrain=flood_landscape();gorge_=gpu_.mesh(terrain.vertices,terrain.indices);
    }
    if(flood_revision_!=simulation.revision()){
        auto works=flood_solids(simulation),water=flood_surface(simulation);
        auto solid=gpu_.stream(works.vertices,works.indices);
        auto surface=water.indices.empty()?nullptr:gpu_.stream(water.vertices,water.indices);
        works_=std::move(solid);flow_=std::move(surface);
        flood_revision_=simulation.revision();
    }
    f.time=simulation.state().tick/120.;f.preview=0;f.walker.reset();
    struct Scope {bool& active;~Scope(){active=false;}} clear{flood_active_};
    flood_active_=true;
    return render({},f);
}
Camera isotope_camera(world::Bench bench){
    switch(bench){
    case world::Bench::detector: return {{0,.22,0},-.24,.54,14.85,.66};
    case world::Bench::generator: return {{0,1.12,0},.44,.46,18.8,.65};
    case world::Bench::fission:
    case world::Bench::fusion: return {{0,1.52,0},.05,.23,15.6,.64};
    case world::Bench::transport: return {{0,1.68,0},-.08,.23,14.,.64};
    case world::Bench::micro: return {{0,1.42,0},.11,.29,13.7,.676};
    }
    throw std::invalid_argument("unknown experiment");
}
Image Viewport::isotopes(const world::IsotopeLab& lab,world::Bench bench,Frame f){
    if(!isotope_state_ || *isotope_state_!=lab.state() || bench_!=bench){
        auto g=isotope_geometry(lab,bench);
        auto mesh=gpu_.stream(g.vertices,g.indices);
        lab_mesh_=std::move(mesh);
        isotope_state_=lab.state();bench_=bench;
    }
    f.time=lab.seconds();f.preview=0;f.walker.reset();
    return render({},f);
}
Image Viewport::lab(const physics::LabState& state,const Frame& f){
    isotope_state_.reset();
    auto g=lab_geometry(state);
    lab_mesh_=gpu_.stream(g.vertices,g.indices);
    return render({},f);
}
Image Viewport::render(const Snapshot& snapshot,const Frame& f){
    const bool show_actor=f.walker.has_value() && !f.preview;
    if(show_actor){
        if(ranger_.rest.indices.empty()) ranger_=ranger();
        auto posed=ranger_.deform(*f.walker);
        character_=gpu_.stream(posed.vertices,posed.indices);
        if(!capsule_){
            auto shape=capsule_geometry(animation::Walker{}.collider());
            capsule_=gpu_.mesh(shape.vertices,shape.indices);
        }
    }
    if(f.preview && !sphere_){
        auto ball=preview_geometry(true),floor=preview_geometry(false);
        sphere_=gpu_.mesh(ball.vertices,ball.indices);
        stage_=gpu_.mesh(floor.vertices,floor.indices);
    }
    auto eye=f.camera.position();
    auto camera=WorldPosition{}.moved(eye);
    auto relative=[&](Vec3 p){return WorldPosition{}.moved(p).relative_to(camera);};
    auto view=look(unit(eye-f.camera.target).value());
    auto proj=Mat4::perspective(f.camera.fov,double(f.width)/f.height,.08,360);
    auto light=unit(f.light==Frame::Light::backlight?Vec3{.275,.23,-1}:Vec3{-.56,1,.37}).value();
    auto valley=std::ranges::find(snapshot.objects,Kind::valley,&Record::kind);
    bool has_water=!f.preview && f.water && (flood_active_?bool(flow_):valley!=snapshot.objects.end());
    double extent=f.preview?4.:flood_active_?43.:25.;
    auto sun=Mat4::translation({0,0,.5})*Mat4::scale({1./extent,1./extent,-1./140})*look(light)
            *Mat4::translation(relative(f.camera.target)*(-1));
    Draw base{};
    base.texture=texture_;
    pack(base,0,proj*view);
    for(unsigned j=0;j<4;++j) base.params[32+j]=1;
    base.params[36]=.65f;
    base.params[38]=has_water?float((flood_active_?.85:valley->transform.position.y-3.4*valley->transform.size.y)-eye.y):0;
    base.params[39]=.62f;
    base.params[40]=float(light.x);base.params[41]=float(light.y);base.params[42]=float(light.z);
    base.params[43]=f.exposure;
    base.params[45]=float(f.time);base.params[46]=f.shadows?1.f:0.f;
    base.params[47]=float(f.light);
    pack(base,48,sun,3);
    gpu_.resize(f.width,f.height);
    bool mirrored=false;
    auto draw=[&](const Record& o,Part part,PipelinePtr pipeline,Transform t){
        Draw d=base;
        d.pipeline=pipeline;
        d.mesh=meshes_.at({{o.kind,part},o.asset});
        auto matrix=Mat4::translation(relative(t.position))*Mat4::rotation(Quaternion::axis_angle({0,1,0},t.yaw));
        if(o.kind==Kind::boulder && part!=Part::collision)
            matrix=matrix*Mat4::rotation(Quaternion::axis_angle({0,0,1},f.roll));
        matrix=matrix*Mat4::scale(t.size);
        pack(d,16,matrix);
        auto& mat=materials_.at(o.asset).surface;
        d.params[36]=float(mat.roughness);d.params[37]=float(mat.metallic);
        if(part!=Part::water) d.params[39]=o.kind==Kind::valley?10.f:
            o.kind==Kind::bridge||o.kind==Kind::fragment?11.f:o.kind==Kind::boulder||o.kind==Kind::pier?12.f:0.f;
        d.params[44]=mirrored?3.f:part==Part::water?4.f:0.f;
        if(part==Part::collision){
            d.params[32]=.18f;d.params[33]=1;d.params[34]=.89f;d.params[44]=1;
        }
        gpu_.draw(d);
    };
    auto actor=[&](const PipelinePtr& pipe){
        Draw d=base;d.pipeline=pipe;
        auto w=*f.walker;w.root=relative(w.root);
        pack(d,16,w.model());
        d.mesh=character_;
        if(pipe==wire_){
            d.mesh=capsule_;
            d.params[32]=.86f;d.params[33]=1;d.params[34]=.24f;d.params[44]=1;
        }else if(mirrored) d.params[44]=3;
        gpu_.draw(d);
    };
    auto geometry=[&](const PipelinePtr& pipe){
        if(show_actor) actor(pipe);
        if(f.preview){
            Draw d=base;
            d.pipeline=pipe;d.mesh=stage_;
            pack(d,16,Mat4::translation(relative({})));gpu_.draw(d);
            d.mesh=sphere_;
            if(auto it=materials_.find(f.preview);it!=materials_.end()){
                auto& a=it->second;
                d.params[44]=6.f;
                for(int j=0;j<3;++j) d.params[32+j]=float((a.color>>(16-8*j))&255)/255;
                d.params[36]=float(a.surface.roughness);d.params[37]=float(a.surface.metallic);
            }else{
                if(warned_!=f.preview) log(Level::warning,"material preview missing asset "+std::to_string(f.preview));
                warned_=f.preview;d.params[44]=5.f;
            }
            gpu_.draw(d);
            return;
        }
        if(flood_active_){
            Draw d=base;d.pipeline=pipe;d.params[44]=mirrored?3.f:0.f;d.params[39]=10.f;
            pack(d,16,Mat4::translation(relative({})));
            d.mesh=gorge_;gpu_.draw(d);d.mesh=works_;gpu_.draw(d);
            return;
        }
        if(lab_mesh_ && snapshot.objects.empty()){
            Draw d=base;d.pipeline=pipe;d.mesh=lab_mesh_;
            pack(d,16,Mat4::translation(relative({})));gpu_.draw(d);
        }
        for(const auto& o:snapshot.objects){
            if(o.kind==Kind::bridge) {
                draw(o,Part::edges,pipe,o.transform);
                if(!f.broken) draw(o,Part::span,pipe,o.transform);
                if(f.road_closed) draw(o,Part::barrier,pipe,o.transform);
            }else draw(o,Part::whole,pipe,o.transform);
        }
    };
    Draw sky=base;
    sky.pipeline=sky_;
    if(isotope_state_ && !flood_active_ && !f.preview && snapshot.objects.empty()){
        sky.params[44]=bench_==world::Bench::generator?9.f:8.f;
    }
    Mat4 rays{};
    for(unsigned i=0;i<3;++i){
        rays.m[i][0]=view.m[0][i]/proj.m[0][0]; rays.m[i][1]=view.m[1][i]/proj.m[1][1];
        rays.m[i][2]=-view.m[2][i];
    }
    pack(sky,16,rays);
    Graph graph({"geometry","camera","materials"});
    Graph::Names lit{"geometry","materials","camera"};
    if(f.shadows){
        graph.add({"Shadow",{"geometry","camera"},{"shadow"},[&]{
            gpu_.begin_shadow();geometry(shadow_);gpu_.end_shadow();
        }});
        lit.push_back("shadow");
    }
    Graph::Names sky_inputs{"camera"};
    if(f.shadows) sky_inputs.push_back("shadow");
    if(has_water){
        graph.add({"Reflection",lit,{"mirror"},[&]{
            gpu_.begin_target(Target::reflection);
            auto reflected=sky;reflected.params[44]=3;gpu_.draw(reflected);
            mirrored=true;geometry(scene_);mirrored=false;
            gpu_.end_target();
        }});
        sky_inputs.push_back("mirror");
    }
    graph.add({"Sky",sky_inputs,{"sky","clear-z"},[&]{gpu_.begin_target(Target::scene);gpu_.draw(sky);}});
    lit.push_back("sky");lit.push_back("clear-z");
    graph.add({"Opaque",lit,{"opaque","depth"},[&]{geometry(scene_);}});
    if(has_water) graph.add({"Water",{"opaque","depth","mirror"},{"composite"},[&]{
        if(flood_active_){
            Draw d=base;d.mesh=flow_;d.pipeline=water_;d.params[44]=7.f;
            pack(d,16,Mat4::translation(relative({})));gpu_.draw(d);
        }else draw(*valley,Part::water,water_,valley->transform);
    }});
    graph.add({"ToneMap-AA",{has_water?"composite":"opaque"},{"display"},[&]{
        gpu_.end_target();
        Draw post=base;post.pipeline=post_;post.params[44]=f.aa?1.f:0.f;gpu_.draw(post);
    }});
    if(f.collision && !f.preview) graph.add({"Collision",{"display","geometry"},{"debug"},[&]{
    if(show_actor) actor(wire_);
    for(const auto& o:snapshot.objects){
        if(o.kind!=Kind::bridge && o.kind!=Kind::boulder) continue;
        if(o.kind==Kind::bridge && f.broken) {
            for(int s:{-1,1}){
                auto t=o.transform;
                t.position=t.position+Quaternion::axis_angle({0,1,0},t.yaw).rotate({s*t.size.x*.325,0,0});
                t.size.x*=.35;draw(o,Part::collision,wire_,t);
            }
        }else draw(o,Part::collision,wire_,o.transform);
    }
    }});
    gpu_.begin({.6f,.8f,.95f,1});
    graph.execute(gpu_,{f.collision && !f.preview?"debug":"display"});
    return gpu_.end(f.capture,f.vsync);
}
}
