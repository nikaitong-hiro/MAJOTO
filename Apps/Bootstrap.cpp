#include "Bootstrap.hpp"
#include "Core/Diagnostics.hpp"
#include "Core/Jobs.hpp"
#include "Core/Math.hpp"
#include "Core/Memory.hpp"
#include "Platform/Platform.hpp"
#include "Renderer/Viewport.hpp"
#include "World/Valley.hpp"
#include <format>
#include <fstream>
#include <algorithm>
#include <array>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <string>
#include <thread>

namespace ge::app {
namespace {
std::size_t check_shader(const char* file) {
    const auto data = platform::read_file(platform::executable_directory()/"Shaders"/file);
    if (data.size() < 32 || std::memcmp(data.data(), "DXBC", 4) != 0)
        throw std::runtime_error(std::string("Invalid DXIL container: ") + file);
    std::uint32_t length;
    std::memcpy(&length, data.data()+24, sizeof length);
    if (length != data.size()) throw std::runtime_error(std::string("Truncated shader: ") + file);
    return data.size();
}
void probe() {
    using namespace math;
    const auto vs = check_shader("Bootstrap.vs.dxil");
    const auto ps = check_shader("Bootstrap.ps.dxil");
    std::cout << "[01] DXIL   VS " << vs << " B  /  PS " << ps << " B\n";
    WorldPosition origin{{7,0,0},{1023.5,0,0}};
    auto rolled = origin.moved({1,0,0});
    GE_REQUIRE(rolled.cell[0] == 8 && rolled.relative_to(origin).x == 1);
    std::cout << "[02] Math   分区 7 → 8，世界位移 1 m\n";
    memory::TrackedHeap heap("bootstrap");
    void* storage = heap.allocate(4096,64);
    memory::Arena arena({static_cast<std::byte*>(storage),4096});
    GE_REQUIRE(arena.allocate(128,64) == storage);
    arena.reset();
    heap.release(storage);
    GE_REQUIRE(heap.stats().live_blocks == 0);
    std::cout << "[03] Heap   峰值 " << heap.stats().peak_bytes << " B，未释放块 0\n";
    const auto count = std::clamp(std::thread::hardware_concurrency(),1u,4u);
    jobs::Executor workers(count);
    jobs::Graph graph;
    std::array<int,2> parts{};
    int total = 0;
    auto left = graph.add("left",[&](auto){ parts[0] = 21; });
    auto right = graph.add("right",[&](auto){ parts[1] = 34; });
    graph.add("join",[&](auto){ total = parts[0]+parts[1]; },{left,right});
    auto report = workers.run(graph);
    GE_REQUIRE(report.completed == 3 && total == 55);
    std::cout << "[04] Jobs   " << count << " 个工作线程，依赖任务 3/3 通过\n";
    for(auto file:{"Scene.vs.dxil","Scene.ps.dxil","Sky.vs.dxil","Sky.ps.dxil","Shadow.vs.dxil","Post.vs.dxil","Post.ps.dxil"}) check_shader(file);
    auto p=assets::load_async(platform::executable_directory()/"Content/ValleyBridge.gpk").get();
    world::Valley test(p.scene);
    std::cout<<"[05] Valley "<<p.assets.size()<<" assets / "<<p.scene.objects.size()<<" objects / bridge "<<test.state().bridge.id<<"\n";
}
}
int launch_cpu(Mode mode, int argc, char** argv) {
    platform::enable_console_utf8();
    const char* name = mode == Mode::editor ? "MAJOTOEditor" : "MAJOTOGame";
    if (argc > 2 || (argc == 2 && std::string_view(argv[1]) != "--check")) {
        std::cerr << "Usage: " << name << " [--check]\n";
        return 2;
    }
    Stopwatch sw;
    std::cout << name << "  " GE_VERSION "   /   Windows x64   /   Valley Bridge\n"
              << "引擎启动诊断 · 尚未初始化图形设备\n\n";
    int status = 0;
    try {
        probe();
        std::cout << "\nREADY   " << std::fixed << std::setprecision(2) << sw.seconds()*1000 << " ms\n";
    } catch (const std::exception& ex) {
        log(Level::error,ex.what());
        status = 1;
    }
    if (argc == 1 && platform::is_standalone_console()) {
        std::cout << "\n按 Enter 键退出。" << std::flush;
        std::cin.get();
    }
    return status;
}
int launch(Mode mode,int argc,char** argv){
    platform::enable_console_utf8();
    if(argc==2 && std::string_view(argv[1])=="--check") return launch_cpu(mode,argc,argv);
    try {
        render::Frame frame;
        std::filesystem::path capture,source,load,save,project,profile_path;
        bool override_light=false;
        std::uint64_t ticks=0,offline=0;
        bool strong=false,walking=false;
        double distance=0;
        rhi::Options options;
        for(int i=1;i<argc;++i){
            std::string_view arg=argv[i];
            auto value=[&](){ if(++i==argc) throw std::invalid_argument("missing argument value"); return argv[i]; };
            if(arg=="--capture") capture=value();
            else if(arg=="--profile") profile_path=value();
            else if(arg=="--project") project=value();
            else if(arg=="--source" && mode==Mode::editor) source=value();
            else if(arg=="--adapter") options.adapter_filter=value();
            else if(arg=="--load") load=value();
            else if(arg=="--save") save=value();
            else if(arg=="--ticks") ticks=std::stoull(value());
            else if(arg=="--offline-ticks") offline=std::stoull(value());
            else if(arg=="--strong") strong=true;
            else if(arg=="--character") walking=true;
            else if(arg=="--walk"){walking=true;distance=std::stod(value());}
            else if(arg=="--debug-gpu") options.debug=true;
            else if(arg=="--collision") frame.collision=true;
            else if(arg=="--no-shadows") frame.shadows=false;
            else if(arg=="--no-water") frame.water=false;
            else if(arg=="--no-aa") frame.aa=false;
            else if(arg=="--material"){
                frame.preview=std::stoull(value());
                frame.camera={{0,.96,0},.45,.29,4.7,.62};
            }
            else if(arg=="--exposure"){
                frame.exposure=std::stof(value());
                if(!(frame.exposure>=.05 && frame.exposure<=10)) throw std::invalid_argument("exposure outside 0.05 ... 10");
            }
            else if(arg=="--light"){
                override_light=true;
                std::string_view label=value();
                if(label=="day") frame.light=render::Frame::Light::day;
                else if(label=="backlight") frame.light=render::Frame::Light::backlight;
                else if(label=="wet") frame.light=render::Frame::Light::wet;
                else throw std::invalid_argument("expected day, backlight or wet");
            }
            else if(arg=="--yaw") frame.camera.yaw=std::stod(value());
            else if(arg=="--1440p"){ frame.width=2560;frame.height=1440; }
            else if(arg=="--size"){
                std::string dims=value();
                auto sep=dims.find('x');
                if(sep==dims.npos) throw std::invalid_argument("expected WIDTHxHEIGHT");
                frame.width=std::stoul(dims.substr(0,sep));frame.height=std::stoul(dims.substr(sep+1));
                if(frame.width<320 || frame.width>7680 || frame.height<180 || frame.height>4320)
                    throw std::invalid_argument("unsupported dimensions");
            }
            else throw std::invalid_argument("Usage: [--check] [--capture file.png] [--1440p] [--debug-gpu] [--collision] [--adapter name] [--yaw radians]");
        }
        bool profiling=!profile_path.empty();
        if(profiling && !capture.empty()) throw std::invalid_argument("Use --capture and --profile in separate runs");
        frame.capture=!capture.empty();frame.vsync=!frame.capture && !profiling;
        auto reading=assets::load_async(project.empty()?platform::executable_directory()/"Content/ValleyBridge.gpk":project);
        std::wstring app=mode==Mode::editor?L"MAJOTOEditor":L"MAJOTOGame";
        platform::Window win(app,frame.width,frame.height,frame.vsync);
        if(frame.width==2560 && frame.vsync) win.toggle_fullscreen();
        auto gpu=rhi::create_d3d12(win.surface(),options);
        auto package=source.empty()?reading.get():assets::import_source(source);
        if(!override_light) frame.light=render::Frame::Light(package.light);
        auto create=[&](){
            auto scene=package.scene;
            if(strong) for(auto& r:scene.objects) if(r.kind==scene::Kind::bridge) r.body.strength=18000.;
            return world::Valley(scene,package.flow.policy,package.flow);
        };
        auto valley=create();
        if(!load.empty()) valley.load_file(load);
        if(distance!=0) valley.move_player(distance,.5);
        if(ticks) valley.advance(ticks);
        if(offline){valley.rules.offline=true;valley.leave();valley.advance(offline,true);valley.enter();}
        if(!save.empty()) valley.save_file(save);
        const auto quick=platform::executable_directory()/(mode==Mode::editor?"preview.save":"valley.save");
        bool running=false,first=true;
        std::wstring status=L"";
        render::Viewport viewport(*gpu,package);
        auto info=gpu->stats();
        std::cout<<"D3D12 | "<<info.adapter<<" | "<<viewport.triangles()<<" triangles loaded\n"
                 <<"LMB orbit / RMB pan / wheel zoom / WASD QE move / C collision / H shadow / R camera / Esc close\n"
                 <<"Space run or pause / Enter reset / T strength / L leave or enter / V walk (W/S) / F5 save / F9 load\n";
        Stopwatch timer,refresh;
        unsigned count=0;
        std::ofstream timings;
        if(profiling){
            timings.exceptions(std::ios::badbit|std::ios::failbit);
            timings.open(profile_path);
            timings<<"sample,width,height,light,exposure,tick,pass,gpu_ms,target_bytes,local_bytes,budget_bytes\n";
        }
        while(win.poll()){
            auto s=win.surface();
            if(!s.width || !s.height){win.wait_for_event();timer.reset();continue;}
            if(frame.vsync){frame.width=s.width;frame.height=s.height;}
            auto& keys=win.input();
            if(keys.pressed[122] && !frame.capture) win.toggle_fullscreen();
            double dt=std::min(timer.seconds(),.1);timer.reset();
            if(keys.pressed[' ']) running=!running;
            if(keys.pressed['T'] || keys.pressed[13]){
                if(keys.pressed['T']) strong=!strong;
                valley=create();running=false;status.clear();
            }
            if(keys.pressed['L']){
                walking=false;frame.camera={};
                if(valley.present()) valley.leave();else valley.enter();
            }
            if(keys.pressed['V'] && valley.present()){
                walking=!walking;frame.camera={};
            }
            try {
                if(keys.pressed[116]){valley.save_file(quick);status=L"已保存";}
                if(keys.pressed[120]){valley.load_file(quick);valley.enter();running=false;status=L"已读档";}
            }catch(const std::exception& e){log(Level::warning,e.what());status=L"存档操作失败";}
            auto old=valley.alerts();
            if(running) valley.update(dt);
            if(old!=valley.alerts()){
                std::cout<<"Alarm: bridge fractured at step "<<valley.event().tick<<std::endl;
                if(frame.vsync) platform::signal_alarm();
            }
            auto snapshot=valley.snapshot();
            frame.broken=valley.damaged();
            frame.road_closed=valley.route_closed();
            frame.time=valley.clock()*world::Valley::delta;
            if(!valley.present()) for(auto& r:package.scene.objects)
                if(r.kind==scene::Kind::valley) snapshot.objects.push_back(r); // distant terrain only
            if(keys.pressed['C']) frame.collision=!frame.collision;
            if(keys.pressed['H']) frame.shadows=!frame.shadows;
            if(keys.pressed['B']) frame.light=render::Frame::Light((int(frame.light)+1)%3);
            auto& state=valley.state();
            frame.roll=(package.scene.get(state.rock_id).transform.position.x-state.rock.p.x)/state.radius;
            if(walking){
                if(frame.vsync && (running || keys.held['W'] || keys.held['S']))
                    valley.move_player(dt*1.62*(keys.held['W']-keys.held['S']),dt);
                frame.walker=valley.player();
                auto& actor=*frame.walker;
                frame.camera.yaw=actor.yaw+(frame.capture?1.125:-1.22);
                frame.camera.pitch=frame.capture?.17:.28;
                frame.camera.radius=frame.capture?3.35:4.1;frame.camera.fov=.74;
                frame.camera.target=actor.root+math::Vec3{0,1.,0};
            }else {frame.walker.reset();frame.camera.input(keys,dt);}
            auto image=viewport.render(snapshot,frame);
            if(profiling){
                gpu->idle(); // serialize measurement; do not interpret timings as frame pacing
                const auto& data=gpu->last_profile();
                ++count;
                if(count<=30) continue;
                for(auto& pass:data.timings) timings<<(count-30)<<','<<frame.width<<','<<frame.height<<','
                    <<unsigned(frame.light)<<','<<frame.exposure<<','<<valley.clock()<<','<<pass.pass<<','<<pass.gpu_ms<<','
                    <<data.target_bytes<<','<<data.local_usage<<','<<data.budget<<'\n';
                if(count==150){timings.close();break;}
                continue;
            }
            if(frame.capture){
                platform::write_png(capture,image.width,image.height,image.rgba);
                auto& profile=gpu->last_profile();
                std::cout<<"Targets="<<(profile.target_bytes>>20)<<" MiB, local="<<(profile.local_usage>>20)
                         <<" MiB, budget="<<(profile.budget>>20)<<" MiB\n";
                for(auto& pass:profile.timings) std::cout<<pass.pass<<" "<<pass.gpu_ms<<" GPU ms\n";
                std::cout<<"Captured ValleyBridge / "<<image.width<<"x"<<image.height<<" / tick "<<snapshot.revision
                    <<" / broken="<<valley.damaged()<<" road_closed="<<valley.route_closed()<<" alerts="<<valley.alerts()
                    <<" event_tick="<<valley.event().tick<<" peak_Ns="<<valley.state().peak_impulse<<" owner="<<valley.owner()<<"\n";
                break;
            }
            ++count;
            if(refresh.seconds()>.25 || first){
                first=false;
                win.set_title(std::format(L"{}  |  山谷断桥  ·  {}  ·  {}  ·  {:.0f} N·s  ·  {:.0f} FPS  |  空格 播放/暂停    Enter 重置    T 阈值    C 碰撞    L 离开/返回    F5/F9 存取  {}",
                    app,running?L"运行":L"暂停",!valley.present()?L"已离开":valley.route_closed()?L"封路":valley.damaged()?L"断桥":L"通行",
                    valley.state().bridge.limit,count/refresh.seconds(),status));
                count=0;refresh.reset();
            }
        }
        gpu->idle();gpu->verify();
        return 0;
    } catch(const std::exception& e){
        log(Level::error,e.what());return 1;
    }
}
} // namespace ge::app
