    using Grid=S::VehicleGrid;
    using Balance=physics::VolumeBalance;
    bool compareWindows=false;
    static const wchar_t* gridName(Grid k){
        return k==Grid::coarse?L"投影粗网格":k==Grid::split?L"原形等分":L"模型采样";
    }
    void gridStudy(Grid k,bool wide,bool outer=false){
        if(run.scene()!=Scene::custom||!run.hasDetail())return;
        run.reconstruction=Method::interior;
        run.wind=0;run.viscous=true;run.heated=false;
#if MAJOTO_HAS_FLOWBOX
        run.projected=true;
#endif
        run.durationMs=1920;
        run.restartVehicle(k,wide,outer);
        reference.clear();
        compareWindows=trend=inspect=true;center();
    }
    void nextGrid(){
        auto p=run.vehicleGrid();
        gridStudy(p==Grid::coarse?Grid::split:p==Grid::split?Grid::measured:Grid::coarse,run.expanded(),run.outer());
    }
    Balance::Result balance(){
        return Balance::read(run.history(),section(),run.flow().config().air.v);
    }
    void paintBalance(){
        d.text(622,434,390,32,L"长短窗对照   /   顺流力",mint,1);
        d.text(998,434,410,32,std::format(L"{}   ·   {}    /    {} ms",gridName(run.vehicleGrid()),
            run.outer()?L"远边界":run.expanded()?L"扩大风洞":L"原风洞",run.durationMs),ink,1,DT_RIGHT);
        if(run.wind){
            d.text(622,480,778,35,L"请将横向分量调回 0，或按 Z 开始新的轴向试验。",gold,1);
            return;
        }
        const auto r=balance();
        const auto& s=r.recent;
        d.box(622,470,786,106,panel);
        d.text(640,472,106,30,L"时窗",dim);
        d.text(758,472,164,30,L"顺流均值",dim,0,DT_RIGHT);
        d.text(934,472,111,30,L"分段极差",dim,0,DT_RIGHT);
        d.text(1060,472,107,30,L"相对波动",dim,0,DT_RIGHT);
        d.text(1180,472,207,30,L"观察结果",dim,0,DT_RIGHT);
        auto row=[&](int y,int duration,const auto& stats,double axial){
            d.text(640,y,105,32,std::format(L"{} ms",duration),ink,1);
            if(stats.complete){
                d.text(758,y,164,32,std::format(L"{:.3f} kN",.001*axial),mint,1,DT_RIGHT);
                d.text(934,y,111,32,std::format(L"{:.2f}%",100.*stats.spread),stats.spread>.03?gold:ink,1,DT_RIGHT);
                d.text(1060,y,107,32,std::format(L"{:.2f}%",100.*stats.rms),stats.rms>.05?gold:ink,1,DT_RIGHT);
            }else d.text(750,y,400,32,std::format(L"还需 {} ms 连续采样",
                duration-int(run.history().size()?run.history().size()-1:0)),dim);
            d.text(1180,y,207,32,!stats.complete?L"等待采样":!stats.flushed?L"包含启动段":
                stats.quiet?L"窗内平稳":L"仍有波动",stats.quiet?mint:gold,1,DT_RIGHT);
        };
        row(502,192,s,s.mean);row(537,960,r,r.axial);
        if(!r.complete){
            const auto& sec=section();
            d.text(622,586,786,32,std::format(L"投影 {:.3f} m²      阻塞比 {:.2f}%      穿越时间 {:.1f} ms",
                sec.area,100.*sec.blockage,sec.transitMs()),ink,1);
            d.text(622,627,786,34,L"长窗使用五个连续的 192 ms 分段，统计三轴力和力矩。",dim,1);
            d.text(622,669,786,34,L"Z 循环切换粗网格、原形等分、模型采样。每次重启 1,920 ms 试验。",dim);
        }else{
            d.text(622,583,786,32,std::format(L"{} – {} ms    /    5 × 192 ms    ·    顺流均值   kN",r.begin,r.end),dim);
            for(int j=0;j<5;j++){
                const int x=622+j*158;
                d.box(x,617,154,34,panel);
                d.text(x,617,154,34,std::format(L"{:.3f}",.001*r.blocks[j]),j==4?mint:ink,1,DT_CENTER);
            }
            auto vec=[&](int y,const wchar_t* tag,F::V a){
                d.text(622,y,205,32,tag,dim);
                int x=828;
                for(int j=0;j<3;j++,x+=193)
                    d.text(x,y,185,32,std::format(L"{}   {:+.2f}",axes[j],j==0?a.x:j==1?a.y:a.z),ink,1,DT_RIGHT);
            };
            vec(654,L"960 ms   /   力   N",r.mean.force());
            vec(688,L"960 ms   /   力矩   N·m",r.mean.torque);
        }
        d.text(622,727,786,31,L"窗内平稳不代表收敛。Z 更换网格并重算    ·    X 切换风洞    ·    E 续算",dim);
    }
