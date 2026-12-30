    std::optional<world::Flood> flood;
    static constexpr render::Camera flood_default_camera{{30.,2.,0.},.49,.68,56.,.72};
    render::Camera flood_camera=flood_default_camera;
    double flood_remainder{};

    void start_flood(bool diverted,physics::Mode mode){
        const bool scripted=flood && flood->scheduled();
        world::Flood next(doc.package(),diverted,scripted?physics::Mode::realtime:mode);
        if(scripted) next.schedule();
        flood=std::move(next);
        flood_remainder=0;
    }

    void advance_flood(){
        const auto previous=flood->alarms();
        const bool automatic=flood->scheduled();
        flood->advance();
        if(automatic && !flood->scheduled()) note=L"自动切换失败，已暂停并保留原模式";
        if(!hidden && flood->alarms()>previous) platform::signal_alarm();
    }

    bool flood_action(int action){
        if(!flood){
            if(action!=dam_trial || lab || graph_open || doc.mode()!=Mode::edit) return false;
            start_flood(false,physics::Mode::realtime);
            flood_camera=flood_default_camera;
            note=L"试验使用当前场景的桥梁阈值与事件图";
            return true;
        }
        const auto mode=flood->mode();
        const bool diverted=flood->state().diverted;
        switch(action){
        case dam_trial:
            flood.reset();
            note=L"已返回场景";
            break;
        case quality:
            if(flood->paused()){
                const auto next=mode==physics::Mode::realtime?physics::Mode::precision:physics::Mode::realtime;
                note=flood->change(next)?L"已切换精度，保留模拟进度与水量":L"精度切换失败，保留当前试验";
            }
            break;
        case single:
            if(flood->paused() && flood->state().tick<world::Flood::duration){
                flood->pause(false);
                note=L"已推进一步";
                advance_flood();
                flood->pause(true);
            }
            break;
        case play:
            if(flood->state().tick==world::Flood::duration) start_flood(diverted,mode);
            flood->pause(!flood->paused());
            note=flood->paused()?L"已暂停，可切换精度或单步推进":L"溃坝试验运行中";
            break;
        case stop:
            start_flood(diverted,mode);
            note=L"试验已重置";
            break;
        case dam_divert:
            if(flood->paused()){
                start_flood(!diverted,mode);
                note=diverted?L"已重置为未开挖侧渠的基准试验":L"已重置为开挖侧渠的对照试验";
            }
            break;
        case dam_save:
        case dam_load:
            if(flood->paused()){
                const auto path=source.parent_path()/"dam-trial.fld";
                if(action==dam_save){
                    if(fs::exists(path) && fs::exists(source) && fs::equivalent(path,source)){
                        note=L"试验存档位置与场景文件冲突";
                        break;
                    }
                    fs::create_directories(path.parent_path());
                    flood->save_file(path);
                    note=L"溃坝试验进度已保存    ·    dam-trial.fld";
                }else{
                    flood->load_file(path);
                    flood_remainder=0;
                    note=L"溃坝试验进度已恢复    ·    dam-trial.fld";
                }
            }
            break;
        case reset:
        case focus:
            flood_camera=flood_default_camera;
            break;
        }
        return true;
    }

    rhi::Image render_flood(render::Viewport& renderer,double dt){
        if(!flood->paused()){
            flood_remainder+=dt*world::Flood::hz;
            while(flood_remainder>=1 && !flood->paused()){
                advance_flood();
                flood_remainder-=1;
            }
            if(flood->state().tick==world::Flood::duration) note=L"试验完成，可重新运行";
        }
        const auto surface=view->surface();
        auto trial=frame;
        trial.camera=flood_camera;
        trial.width=surface.width;
        trial.height=surface.height;
        trial.preview=0;
        trial.capture=hidden;
        trial.vsync=!hidden;
        return renderer.flood(*flood,trial);
    }

    template<class Button>
    void draw_flood(HDC dc,int rx,const Button& button){
        const auto& s=flood->state();
        const auto& water=flood->frame();
        const bool paused=flood->paused(),fine=flood->mode()==physics::Mode::precision;
        const bool complete=s.tick==world::Flood::duration;
        auto at=[](unsigned tick){
            return tick?std::format(L"{:.3f} s",double(tick)/world::Flood::hz):std::wstring(L"—");
        };
        button({left+12,15,94,34},dam_trial,L"‹ 返回场景");
        button({left+114,15,106,34},quality,fine?L"切至实时":L"切至高精度",false,paused);
        button({left+228,15,58,34},single,L"单步",false,paused && !complete);
        button({left+294,13,100,38},play,paused?(complete?L"重新运行":L"▶   运行"):L"Ⅱ   暂停",true);
        button({left+402,13,62,38},stop,L"重置");
        text(dc,{w-250,0,226,top},L"数值采样   /   120 Hz",muted,1,DT_RIGHT);

        text(dc,{18,top+4,188,42},L"河谷溃坝试验",bright,2);
        fill(dc,{0,top+46,left,1},edge);
        text(dc,{18,top+56,188,30},L"侧渠对照",bright,1);
        text(dc,{18,top+84,188,28},s.diverted?L"侧渠已开挖":L"侧渠未开挖",s.diverted?mint:muted,0);
        button({18,top+119,left-36,36},dam_divert,s.diverted?L"关闭侧渠并重置":L"开挖侧渠并重置",s.diverted && paused,paused);
        text(dc,{18,top+164,188,28},L"暂停后可切换对照",muted,0);
        fill(dc,{18,top+208,left-36,1},edge);
        text(dc,{18,top+216,188,34},L"实时事件",bright,1);
        int ey=top+257;
        auto event=[&](std::wstring_view name,std::wstring value,COLORREF color=bright){
            text(dc,{18,ey,99,31},name,muted,0);
            text(dc,{115,ey,left-133,31},value,color,1,DT_RIGHT);
            ey+=37;
        };
        event(L"坝体溃决",at(s.breach),s.breach?gold:bright);
        event(L"洪水到达桥位",at(s.arrival),s.arrival?blue:bright);
        event(L"桥梁断裂",at(s.fracture),s.fracture?gold:bright);
        event(L"道路封闭",s.road?L"已封闭":L"未封闭",s.road?gold:bright);
        event(L"本地警报",std::to_wstring(flood->alarms()),flood->alarms()?gold:bright);

        const auto& stat=flood->depth_time();
        fill(dc,{18,ey+5,left-36,1},edge);
        text(dc,{18,ey+14,left-36,30},L"水深 ≥ 0.10 m    /    计时",blue,1);
        ey+=50;
        auto seconds=[](uint64_t count){return std::format(L"{:.3f} s",double(count)/world::Flood::hz);};
        event(L"累计",seconds(stat.total),mint);
        event(L"本次连续",seconds(stat.run));
        event(L"最长连续",seconds(stat.longest));
        if(flood->sample_start())text(dc,{18,ey,left-36,30},std::format(L"旧档从第 {} 步后统计",flood->sample_start()),gold,0);

        text(dc,{left+15,top,260,bar},L"试验视口    /    拖动旋转 · 滚轮缩放",muted,0);
        button({rx-94,top+6,80,28},reset,L"复位视角");
        text(dc,{rx+18,top+4,right-36,42},L"水流与桥梁",bright,2);
        fill(dc,{rx,top+46,right,1},edge);
        int sy=top+56;
        auto metric=[&](std::wstring_view name,std::wstring value,COLORREF color=bright){
            text(dc,{rx+18,sy,116,32},name,muted,0);
            text(dc,{rx+132,sy,right-153,32},value,color,1,DT_RIGHT);
            sy+=36;
        };
        const std::wstring precision=fine?L"高精度":L"实时";
        metric(L"求解模式",precision+(complete?L"  ·  完成":paused?L"  ·  暂停":L"  ·  运行"),mint);
        metric(L"水量",std::format(L"{:.3f} m³",water.total()),blue);
        metric(L"库区 / 下游",std::format(L"{:.1f} / {:.1f} m³",water.volume[0],water.volume[1]+water.volume[2]));
        metric(L"桥位水深 / 峰值",std::format(L"{:.2f} / {:.2f} m",water.depth,s.max_depth));
        metric(L"淹没面积",std::format(L"{:.1f} m²",water.area));
        metric(L"侧渠区水量",std::format(L"{:.1f} m³",water.bypass));
        sy+=6;fill(dc,{rx+18,sy,right-36,1},edge);sy+=12;
        metric(L"桥梁冲量",std::format(L"{:.1f} N·s",s.bridge_impulse),s.fracture?gold:bright);
        metric(L"桥梁断裂阈值",std::format(L"{:.0f} N·s",flood->strength()),gold);
        metric(L"坝体冲量",std::format(L"{:.0f} N·s",s.panel_impulse));
        metric(L"坝体溃决阈值",std::format(L"{:.0f} N·s",world::Flood::panel_limit));
        metric(L"桥梁状态",s.fracture?L"已断裂":L"完好",s.fracture?gold:mint);

        const int by=h-bottom,track=rx-left-38;
        text(dc,{left+18,by+9,130,36},L"模拟时间",bright,1);
        text(dc,{rx-180,by+9,160,36},std::format(L"{:.3f} / {:.3f} s",double(s.tick)/world::Flood::hz,
            double(world::Flood::duration)/world::Flood::hz),mint,4,DT_RIGHT);
        fill(dc,{left+18,by+61,track,6},edge);
        fill(dc,{left+18,by+61,int(track*s.tick/world::Flood::duration),6},mint);
        for(unsigned tick:{s.breach,s.arrival,s.fracture}){
            if(tick) fill(dc,{left+18+int((track-3)*tick/world::Flood::duration),by+56,3,16},gold);
        }
        text(dc,{left+18,by+76,150,28},std::format(L"步号 {:04}",s.tick),muted,4);
        button({rx-196,by+76,84,28},dam_save,L"保存试验",false,paused);
        button({rx-104,by+76,84,28},dam_load,L"读取试验",false,paused);
        fill(dc,{0,h-29,w,29},dark);
        text(dc,{16,h-29,w-30,29},note,mint,0);
    }
