    std::optional<world::IsotopeLab> isotope;
    world::Bench isotope_bench=world::Bench::detector;
    render::Camera isotope_camera;
    double isotope_remainder{};
    std::optional<std::uint64_t> isotope_catchup;

    void restart_isotopes(physics::Mode mode){
        isotope.emplace(mode);
        isotope_remainder=0;
        isotope_catchup.reset();
    }

    bool isotope_action(int action){
        using Lab=world::IsotopeLab;
        using world::Bench;
        if(!isotope){
            if(action!=iso_trial || flood || lab || graph_open || doc.mode()!=Mode::edit) return false;
            restart_isotopes(physics::Mode::realtime);
            isotope_bench=Bench::detector;
            isotope_camera=render::isotope_camera(isotope_bench);
            note=L"参考能量与游戏时钟分开显示    ·    可暂停检查";
            return true;
        }
        const bool paused=isotope->paused();
        const auto remaining=Lab::limit-isotope->state().clock;
        const auto mode=isotope->state().mode;
        const auto path=source.parent_path()/"isotope-trial.iso";
        switch(action){
        case iso_trial:
            isotope.reset();
            note=L"已返回场景";
            break;
        case iso_detector:
        case iso_generator:
        case iso_micro:
        case iso_fission:
        case iso_fusion:
        case iso_transport:{
            const auto next=Bench(action-iso_detector);
            if(isotope_bench!=next){
                isotope_bench=next;
                isotope_camera=render::isotope_camera(next);
            }
            break;
        }
        case reset:
        case focus:
            isotope_camera=render::isotope_camera(isotope_bench);
            break;
        case play:
            isotope->pause(!paused);
            isotope_catchup.reset();
            note=isotope->paused()?L"已暂停":L"实验运行中";
            break;
        case stop:
            restart_isotopes(mode);
            note=L"已重置核物理实验";
            break;
        case quality:
            if(paused){
                const auto next=mode==physics::Mode::realtime?physics::Mode::precision:physics::Mode::realtime;
                note=isotope->change(next)?L"已切换精度，保留实验进度":L"精度切换失败";
            }
            break;
        case single:
        case iso_fast:
            if(paused && remaining){
                const auto ticks=std::min<std::uint64_t>(remaining,action==single?1:8*Lab::hz);
                isotope->pause(false);
                isotope->advance(ticks);
                isotope->pause(true);
                isotope_catchup.reset();
                note=action==single?L"已推进一步":std::format(L"已快进 {:.3f} 秒",double(ticks)/Lab::hz);
            }
            break;
        case iso_distance_down:
        case iso_distance_up:
        case iso_shield:
        case iso_online:
        case iso_cooling:
            if(paused){
                auto next=isotope->state().settings;
                if(action==iso_distance_down) next.distance=std::max(2.,next.distance-1.);
                if(action==iso_distance_up) next.distance=std::min(12.,next.distance+1.);
                if(action==iso_shield) next.shield=!next.shield;
                if(action==iso_online) next.online=!next.online;
                if(action==iso_cooling) next.cooling=!next.cooling;
                note=isotope->setup(next)?L"已更新实验设置":L"设置修改失败";
            }
            break;
        case iso_policy:
            if(paused){
                auto next=isotope->state().policy;
                next.offline=!next.offline;
                note=isotope->rules(next)?L"已更新离线演化策略":L"离线演化策略修改失败";
                isotope_catchup.reset();
            }
            break;
        case iso_catch:
            if(paused){
                if(!isotope_catchup) isotope_catchup=std::min(Lab::limit,isotope->state().clock+8*Lab::hz);
                const auto tick=isotope->state().tick,clock=isotope->state().clock;
                isotope->catch_up(*isotope_catchup,true);
                note=isotope->state().tick!=tick?std::format(L"已补算 {:.3f} 秒    ·    再次读取同一时钟无需补算",double(isotope->state().tick-tick)/Lab::hz):
                    isotope->state().clock!=clock?L"离线演化关闭，模拟状态保持原样":L"该绝对时钟已处理";
            }
            break;
        case iso_save:
        case iso_load:
            if(paused){
                if(action==iso_save){
                    if(fs::exists(path) && fs::exists(source) && fs::equivalent(path,source)){
                        note=L"试验存档位置与场景文件冲突";
                        break;
                    }
                    fs::create_directories(path.parent_path());
                    isotope->save_file(path);
                    note=L"实验进度已保存    ·    isotope-trial.iso";
                }else{
                    isotope->load_file(path);
                    isotope_remainder=0;
                    isotope_catchup.reset();
                    note=L"实验进度已恢复    ·    isotope-trial.iso";
                }
            }
            break;
        }
        return true;
    }

    rhi::Image render_isotopes(render::Viewport& renderer,double dt){
        using Lab=world::IsotopeLab;
        if(!isotope->paused()){
            isotope_remainder+=dt*Lab::hz;
            const auto ticks=std::min(static_cast<std::uint64_t>(isotope_remainder),Lab::limit-isotope->state().clock);
            if(ticks){
                isotope->advance(ticks);
                isotope_remainder-=double(ticks);
                if(isotope->state().clock==Lab::limit) note=L"已到达模拟时钟上限";
            }
        }
        const auto surface=view->surface();
        auto trial=frame;
        trial.camera=isotope_camera;
        const double aspect=double(surface.width)/surface.height;
        trial.camera.radius*=std::max(1.,1.57/aspect);
        trial.width=surface.width;
        trial.height=surface.height;
        trial.preview=0;
        trial.capture=hidden;
        trial.vsync=!hidden;
        return renderer.isotopes(*isotope,isotope_bench,trial);
    }

    template<class Button>
    void draw_isotopes(HDC dc,int rx,const Button& button){
        namespace nuc=physics::nuclear;
        using world::Bench;
        const auto& state=isotope->state();
        const auto& s=state.settings;
        const auto& energy=state.energy;
        const auto result=isotope->output();
        const bool paused=isotope->paused(),fine=state.mode==physics::Mode::precision;
        const bool complete=state.clock==world::IsotopeLab::limit;
        constexpr COLORREF isotope_gold=rgb(0xffc854),isotope_blue=rgb(0x70d8e7),isotope_gray=rgb(0xb4bac4);
        button({left+12,15,94,34},iso_trial,L"‹ 返回场景");
        button({left+114,15,106,34},quality,fine?L"切至实时":L"切至高精度",false,paused);
        button({left+228,15,58,34},single,L"单步",false,paused && !complete);
        button({left+294,15,68,34},iso_fast,L"+8 秒",false,paused && !complete);
        button({left+370,13,92,38},play,paused?L"▶   运行":L"Ⅱ   暂停",!complete,!complete);
        button({left+470,13,62,38},stop,L"重置");
        text(dc,{w-235,0,211,top},L"核物理实验    /    0.8.32",muted,1,DT_RIGHT);

        const int tab=std::min(114,(rx-left-100)/6);
        button({left+12,top+6,tab-6,28},iso_detector,L"探测",isotope_bench==Bench::detector);
        button({left+12+tab,top+6,tab-6,28},iso_generator,L"余热",isotope_bench==Bench::generator);
        button({left+12+tab*2,top+6,tab-6,28},iso_micro,L"衰变",isotope_bench==Bench::micro);
        button({left+12+tab*3,top+6,tab-6,28},iso_fission,L"裂变",isotope_bench==Bench::fission);
        button({left+12+tab*4,top+6,tab-6,28},iso_fusion,L"聚变",isotope_bench==Bench::fusion);
        button({left+12+tab*5,top+6,tab-6,28},iso_transport,L"输运",isotope_bench==Bench::transport);
        button({rx-86,top+6,72,28},reset,L"复位视角");

        text(dc,{18,top+4,188,42},L"核物理实验",bright,2);
        fill(dc,{0,top+46,left,1},edge);
        text(dc,{18,top+55,188,29},L"探测条件",bright,1);
        text(dc,{18,top+87,188,27},std::format(L"模拟距离      {:.0f} m",s.distance),blue,0);
        button({18,top+117,90,30},iso_distance_down,L"近 1 m",false,paused && s.distance>2);
        button({116,top+117,90,30},iso_distance_up,L"远 1 m",false,paused && s.distance<12);
        button({18,top+154,188,30},iso_shield,s.shield?L"屏蔽 · 开启":L"屏蔽 · 关闭",s.shield && paused,paused);

        fill(dc,{18,top+197,188,1},edge);
        text(dc,{18,top+202,188,32},L"发电与冷却",bright,1);
        button({18,top+241,188,30},iso_online,s.online?L"热源 · 开启":L"热源 · 停机",s.online && paused,paused);
        button({18,top+277,188,30},iso_cooling,s.cooling?L"冷却 · 开启":L"冷却 · 关闭",s.cooling && paused,paused);

        fill(dc,{18,top+321,188,1},edge);
        text(dc,{18,top+326,188,32},L"离线模拟",bright,1);
        button({18,top+364,188,30},iso_policy,state.policy.offline?L"离线演化 · 允许":L"离线演化 · 禁用",state.policy.offline && paused,paused);
        button({18,top+401,188,30},iso_catch,L"补算至目标时钟",false,paused);
        const auto end=isotope_catchup.value_or(std::min(world::IsotopeLab::limit,state.clock+8*world::IsotopeLab::hz));
        text(dc,{18,top+439,188,25},std::format(L"绝对目标  {:.3f} s",double(end)/world::IsotopeLab::hz),muted,0);
        text(dc,{18,top+476,188,25},L"暂停时可修改实验设置",muted,0);

        const auto title=isotope_bench==Bench::detector?L"探测器读数":
            isotope_bench==Bench::generator?L"RBMK · 虚构电站":
            isotope_bench==Bench::fission?L"铀 · 裂变示意":
            isotope_bench==Bench::fusion?L"氢到氦 · 净聚变":
            isotope_bench==Bench::transport?L"粒子输运 · 游戏":L"衰变链样本";
        text(dc,{rx+18,top+4,right-36,42},title,bright,2);
        fill(dc,{rx,top+46,right,1},edge);
        int y=top+56;
        auto metric=[&](std::wstring_view name,std::wstring value,COLORREF color=bright){
            text(dc,{rx+18,y,128,29},name,muted,0);
            text(dc,{rx+140,y,right-159,29},value,color,1,DT_RIGHT);
            y+=33;
        };
        auto rule=[&]{y+=5;fill(dc,{rx+18,y,right-36,1},edge);y+=11;};
        if(isotope_bench==Bench::detector){
            metric(L"期望探测计数 / s",std::format(L"{:.3f}",result.signal),isotope_blue);
            metric(L"活度 / s",std::format(L"{:.3f}",result.activity),isotope_gold);
            metric(L"屏蔽",s.shield?L"开启":L"关闭");
            metric(L"模拟距离",std::format(L"{:.0f} m",s.distance));
        }else if(isotope_bench==Bench::generator){
            metric(L"供电功率",std::format(L"{:.3f}",result.power),mint);
            metric(L"余热",std::format(L"{:.3f}",result.afterheat),isotope_gold);
            metric(L"累计输入",std::format(L"{:.3f}",energy.supplied));
            metric(L"累计发电",std::format(L"{:.3f}",energy.generated));
            metric(L"剩余热量",std::format(L"{:.3f}",energy.heat));
            metric(L"累计散热",std::format(L"{:.3f}",energy.rejected));
            metric(L"能量收支残差",std::format(L"{:.2e}",nuc::balance(energy)),isotope_blue);
        }else if(isotope_bench==Bench::transport){
            const auto board=isotope->markers();
            metric(L"飞行中",std::to_wstring(board.moving));
            metric(L"被遮挡",std::to_wstring(board.blocked),isotope_gold);
            metric(L"探测器命中",std::to_wstring(board.observed),isotope_blue);
            metric(L"离开范围",std::to_wstring(board.missed));
        }else if(isotope_bench==Bench::fission||isotope_bench==Bench::fusion){
            const auto data=isotope->reaction(isotope_bench);
            const bool split=isotope_bench==Bench::fission;
            metric(split?L"铀标记":L"氢标记",std::to_wstring(data.remaining),isotope_gold);
            metric(split?L"碎片标记":L"氦标记",std::to_wstring(data.products),isotope_blue);
            metric(L"累计游戏事件",std::to_wstring(data.completed));
            metric(split?L"平均能量约":L"总能量约",std::format(L"{:g} MeV",data.referenceMeV),mint);
            metric(L"每次约",std::format(L"{:.3e} J",data.eventJ()));
            metric(L"数据范围",split?L"单次参考":L"含中微子");
        }else{
            const auto count=isotope->counts();
            metric(L"样本总数",std::to_wstring(world::IsotopeLab::size));
            metric(L"父核 · 黄色",std::to_wstring(count.parent),isotope_gold);
            metric(L"子核 · 青色",std::to_wstring(count.daughter),isotope_blue);
            metric(L"稳定核 · 灰色",std::to_wstring(count.stable),isotope_gray);
        }
        rule();
        if(isotope_bench<=Bench::micro){
        metric(L"父核 A",std::format(L"{:.2f}",state.material.parent),isotope_gold);
        metric(L"子核 B",std::format(L"{:.2f}",state.material.daughter),isotope_blue);
        metric(L"稳定核 C",std::format(L"{:.2f}",state.material.stable),isotope_gray);
        }
        metric(L"模拟时间",std::format(L"{:.3f} s",isotope->seconds()));
        metric(L"求解模式",fine?L"高精度":L"实时",mint);
        if(isotope_bench<=Bench::micro)metric(L"父核半衰期",state.events?L"已到达":L"未到达",state.events?isotope_gold:muted);
        text(dc,{rx+18,y+10,right-36,26},L"时间和材料为游戏设定",muted,0);

        const int by=h-bottom,track=rx-left-38;
        text(dc,{left+18,by+9,170,36},L"独立样品 A → B → C",bright,1);
        text(dc,{rx-220,by+9,200,36},paused?L"暂停":L"运行中",mint,1,DT_RIGHT);
        const auto& material=state.material;
        const double total=material.parent+material.daughter+material.stable;
        const int a=int(track*material.parent/total);
        const int ab=int(track*(material.parent+material.daughter)/total);
        fill(dc,{left+18,by+57,a,7},isotope_gold);
        fill(dc,{left+18+a,by+57,ab-a,7},isotope_blue);
        fill(dc,{left+18+ab,by+57,track-ab,7},isotope_gray);
        text(dc,{left+18,by+75,180,27},std::format(L"步号 {}",state.tick),muted,4);
        button({rx-196,by+75,84,28},iso_save,L"保存实验",false,paused);
        button({rx-104,by+75,84,28},iso_load,L"读取实验",false,paused);
        fill(dc,{0,h-29,w,29},dark);
        text(dc,{16,h-29,w-30,29},note,mint,0);
    }
