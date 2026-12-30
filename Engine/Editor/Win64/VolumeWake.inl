    using Wake=ge::physics::VolumeWake;
    bool trend=false;
    bool savedExpanded=false,savedOuter=false;
    struct SectionCache{
        bool valid{},high{},wide{},outer{},detail{},side{};
        Wake::Section value{};
    } sectionData;
    const Wake::Section& section(){
        auto& a=sectionData;
        if(!a.valid||a.high!=run.fine()||a.wide!=run.expanded()||a.outer!=run.outer()||a.detail!=run.measured()||a.side!=run.side())
            a={true,run.fine(),run.expanded(),run.outer(),run.measured(),run.side(),Wake::section(run.flow())};
        return a.value;
    }
    Wake::Check recent(){
        return Wake::recent(run.history(),section(),run.flow().config().air.v,{});
    }
    void wakeStudy(){
        if(run.scene()!=Scene::custom||!run.hasDetail())return;
        reference.clear();
        run.reconstruction=Method::interior;
        run.wind=0;run.viscous=true;run.heated=false;
#if MAJOTO_HAS_FLOWBOX
        run.projected=true;
#endif
        run.durationMs=960;
        if(run.measured())run.start(Scene::custom,true);
        else run.geometry(true);
        trend=inspect=true;center();
    }
    void switchDomain(bool farField=false){
        if(run.scene()!=Scene::custom)return;
        auto prior=series();
        saved=run.reconstruction;savedMeasured=run.measured();savedExpanded=run.expanded();savedOuter=run.outer();
        if(farField)run.restartVehicle(run.vehicleGrid(),true,!savedOuter);
        else run.expand(!savedExpanded);
        reference=std::move(prior);center();inspect=true;
    }
    void paintTrend(){
        d.text(622,434,435,32,L"长时观察   /   顺流力   ·   kN",mint,1);
        d.text(1032,434,376,32,std::format(L"{}    /    {} ms",run.outer()?L"远边界":run.expanded()?L"扩大风洞":L"原风洞",run.durationMs),ink,1,DT_RIGHT);
        const auto now=series();
        d.box(622,470,786,146,panel);
        if(!now.empty()||!reference.empty()){
            double lo=1.e100,hi=-lo;
            for(auto a:{&now,static_cast<const std::vector<Point>*>(&reference)})
                for(auto p:*a){lo=std::min(lo,p.mean);hi=std::max(hi,p.mean);}
            const double pad=std::max(.01,.1*(hi-lo));hi+=pad;lo-=pad;
            auto pixel=[&](int ms){return 722+int(665.*ms/run.durationMs);};
            auto Yat=[&](double v){return 480+int(92.*(hi-v)/(hi-lo));};
            if(!now.empty()&&now.back().ms>=192){
                auto end=now.back().ms;
                for(int j=0;j<3;j++){
                    const int x=pixel(end-(3-j)*64);
                    d.box(x,474,std::max(1,pixel(end-(2-j)*64)-x),106,j==1?RGB(25,68,75):RGB(22,50,64));
                }
            }
            for(int n=0;n<3;n++){
                const double v=hi-(hi-lo)*n*.5;
                d.line(722,Yat(v),1388,Yat(v),edge);
                d.text(628,Yat(v)-10,85,22,std::format(L"{:.2f}",v),dim,5,DT_RIGHT);
            }
            auto plot=[&](const auto& a,COLORREF col){
                for(size_t j=1;j<a.size();j++)d.line(pixel(a[j-1].ms),Yat(a[j-1].mean),pixel(a[j].ms),Yat(a[j].mean),col);
            };
            plot(reference,gold);plot(now,mint);
            d.text(640,584,340,26,L"当前    /    最近 40 ms 平均力",mint);
            if(!reference.empty())d.text(975,584,411,26,std::format(L"上次    /    {}",priorName()),gold,0,DT_RIGHT);
        }else d.text(636,520,760,34,L"等待 40 ms    /    仅显示完整时间窗",dim,1,DT_CENTER);
        if(run.wind){
            d.text(625,637,775,36,L"已有横向风。恢复轴向来流后才能比较迎风面积和阻力系数。",gold,1);
            return;
        }
        const auto& sec=section();const auto r=recent();
        d.text(622,620,786,31,std::format(L"迎风投影 {:.3f} m²      阻塞比 {:.2f}%      来流穿越时间 {:.1f} ms",
            sec.area,100.*sec.blockage,sec.transitMs()),ink,1);
        if(!r.complete){
            d.text(622,660,786,35,L"载荷统计需 3 段连续的 64 ms 样本。W 启动 960 ms 模型试验。",gold,1);
        }else{
            d.text(622,652,786,32,std::format(L"{} – {} ms   /   分段均值    {:.3f}     {:.3f}     {:.3f}  kN",
                r.begin,r.end,.001*r.blocks[0],.001*r.blocks[1],.001*r.blocks[2]),ink,1);
            d.text(622,687,786,32,std::format(L"均值 {:.3f} kN      模拟 Cd {:.3f}      极差 {:.2f}%      波动 {:.2f}%",
                .001*r.mean,sec.coefficient(r.mean),100.*r.spread,100.*r.rms),ink,1);
        }
        const wchar_t* state=!r.complete?L"等待采样":!r.flushed?L"窗口仍含启动段":r.quiet?L"近期载荷平稳":L"近期载荷有波动";
        d.text(622,727,310,31,state,r.quiet?mint:gold,1);
        d.text(916,727,492,31,L"仅检查短窗    /    Q 切换曲线    ·    E 继续积分",dim,0,DT_RIGHT);
    }
