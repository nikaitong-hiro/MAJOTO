    using Method=F::Reconstruction;
    bool inspect=false;
    struct Point {int ms;double mean;};
    std::vector<Point> reference;
    bool savedMeasured=false;
    void changeGeometry(){
        if(!run.hasDetail()||run.scene()!=Scene::custom)return;
        auto prior=run.fine()?series():std::vector<Point>{};
        reference=std::move(prior);
        saved=run.reconstruction;savedMeasured=run.measured();savedExpanded=run.expanded();savedOuter=run.outer();
        run.geometry(!run.measured());center();inspect=true;
    }
    Method saved=Method::standard;
    static const wchar_t* name(Method method){
        return method==Method::standard?L"原算法":method==Method::interior?L"内部面修正":L"含镜像壁面";
    }
    double along(F::V v)const{
        const auto a=run.flow().config().air.v;
        return dot(a,v)/std::hypot(a.x,a.z);
    }
    std::vector<Point> series()const{
        const auto& a=run.history();
        std::vector<Point> result;
        for(size_t i=1;i<a.size();i++){
            const auto& b=a[i];const auto& c=a[i>40?i-40:0];
            if(b.ms-c.ms==40)
                result.push_back({b.ms,along(b.impulse.force()-c.impulse.force())/(b.ms-c.ms)});
        }
        return result; // kN, never mix incomplete and complete windows
    }
    void changeMethod(){
        auto prior=series();
        {reference=std::move(prior);saved=run.reconstruction;savedMeasured=run.measured();savedExpanded=run.expanded();savedOuter=run.outer();}
        run.reconstruction=Method((int(run.reconstruction)+1)%3);
        run.start(run.scene(),run.fine());inspect=true;
    }
    const wchar_t* priorName()const{
        if(savedExpanded!=run.expanded()||savedOuter!=run.outer())return savedOuter?L"远边界":savedExpanded?L"扩大风洞":L"原风洞";
        if(savedMeasured!=run.measured())return savedMeasured?L"模型外形":L"投影外形";
        return name(saved);
    }
    void studyPreset(){
        if(!run.custom())return;
        reference.clear();inspect=true;trend=false;
        run.reconstruction=Method::interior;
        run.wind=0;run.heated=false;run.viscous=true;
#if MAJOTO_HAS_FLOWBOX
        run.projected=true;
#endif
        run.durationMs=240;
        run.start(Scene::custom,run.fine());center();
    }
    void paintLoads(){
        const auto window=run.window();
        const auto now=series();
        const auto& m=window.mean;
        const int span=window.endMs-window.beginMs;
        d.text(622,434,460,32,L"沿来流载荷   /   40 ms 滑动平均",mint,1);
        d.text(1050,434,358,32,std::format(L"{}     ·     {}",name(run.reconstruction),
            run.scene()==Scene::custom&&run.projected?L"预处理":L"均匀初场"),ink,1,DT_RIGHT);
        d.box(622,470,786,146,panel);
        if(now.empty()&&reference.empty()){
            d.text(640,493,745,41,L"累计满 40 ms 后显示曲线",ink,2,DT_CENTER);
            d.text(638,543,750,39,run.durationMs<40?L"L 切到 160 ms，或用 V 启动载具长测":
                L"按 M 切换算法，可保留上一条曲线对照",dim,1,DT_CENTER);
        }else{
            double lo=1.e100,hi=-1.e100;
            for(auto line:{&now,static_cast<const std::vector<Point>*>(&reference)})
                for(auto p:*line){lo=std::min(lo,p.mean);hi=std::max(hi,p.mean);}
            const double pad=std::max(.01,.1*(hi-lo));hi+=pad;lo-=pad;
            auto Xat=[&](int t){return 732+int(653.*(t-40)/std::max(1,run.durationMs-40));};
            auto Yat=[&](double f){return 483+int(91.*(hi-f)/(hi-lo));};
            for(int i=0;i<3;i++){
                double v=hi-(hi-lo)*.5*i;
                d.line(732,Yat(v),1385,Yat(v),edge);
                d.text(627,Yat(v)-10,92,22,std::format(L"{:.2f}",v),dim,5,DT_RIGHT);
            }
            auto plot=[&](const std::vector<Point>& a,COLORREF col){
                for(size_t i=1;i<a.size();i++)d.line(Xat(a[i-1].ms),Yat(a[i-1].mean),Xat(a[i].ms),Yat(a[i].mean),col);
                if(!a.empty())d.box(Xat(a.back().ms)-3,Yat(a.back().mean)-3,6,6,col);
            };
            plot(reference,gold);plot(now,mint);
            d.text(636,584,125,26,L"kN   /   40 ms",dim);
            d.text(760,584,230,26,std::format(L"当前  {}",name(run.reconstruction)),mint,0,DT_CENTER);
            if(!reference.empty())d.text(990,584,250,26,std::format(L"上次  {}",priorName()),gold,0,DT_CENTER);
            d.text(1240,584,144,26,std::format(L"{} ms",run.durationMs),dim,0,DT_RIGHT);
        }
        if(!span){
            d.text(622,627,786,35,L"等待完整的毫秒采样。切换网格后重新累计。",dim,1);
            return;
        }
        auto cell=[&](int x,int y,const Str& label,const Str& body,COLORREF col=ink){
            d.text(x,y,175,32,label,dim);
            d.text(x+148,y,226,32,body,col,1,DT_RIGHT);
        };
        auto kn=[&](F::V v){return std::format(L"{:+.3f} kN",along(v)*.001);};
        d.text(622,625,410,32,std::format(L"{} – {} ms    /    {}",window.beginMs,window.endMs,
            span<40?L"累计中":L"完整窗口"),ink,1);
        cell(1028,625,L"合力",kn(m.force()),mint);
        cell(622,658,L"近壁静压贡献",kn(m.pressure-m.faceAdjust));
        cell(1028,658,L"壁面压力修正",kn(m.faceAdjust));
        cell(622,691,L"压力合计",kn(m.pressure));
        cell(1028,691,L"黏性力",std::format(L"{:+.4f} N",along(m.viscous)));
        auto other=std::find_if(reference.begin(),reference.end(),[&](Point p){return p.ms==window.endMs;});
        if(span==40&&other!=reference.end()){
            cell(622,728,L"上次同窗",std::format(L"{:+.3f} kN",other->mean),gold);
            cell(1028,728,L"本次减上次",std::format(L"{:+.3f} kN",along(m.force())*.001-other->mean),mint);
        }else d.text(622,729,786,30,L"M 切换算法并重算    ·    A 返回探针    ·    改变工况或网格会清除对照",dim);
    }
