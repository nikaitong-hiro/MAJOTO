// Draw the shared airport document controls with the native studio's bitmap backend.
int launch_airport(const fs::path& source,const fs::path& evidence,const fs::path& models)try{
    using namespace airport;
    bool check=!evidence.empty();
    auto path=check?fs::absolute(evidence)/"East36.mja":source.empty()?workspace():fs::absolute(source);
    if(check)fs::create_directories(evidence);
    Panel desk(path,true,check);
    if(!models.empty())desk.router=ai::Router::load(models,path);
    platform::Window window(L"MAJOTO  /  东屿机场   ·   RWY 36",1536,864,!check);
    Bitmap surface(1536,864);
    physics::FixedWing aircraft;aircraft.reset(1,{1400.,0.,1020.});
    auto load=[&]{
        double watts=0.;
#if MAJOTO_HAS_ELECTRIC
        if(desk.doc.layout().at(radar).active){
            auto on=physics::avionics::equipment(aircraft,true);
            auto off=physics::avionics::equipment(aircraft,false);
            watts=std::max(0.,on.dc.loadW+on.alternating.realW-off.dc.loadW-off.alternating.realW);
        }
#endif
        return watts;
    };
    auto draw=[&]{
        desk.draw(true);
        const auto dc=surface.dc;
        for(const auto& m:desk.marks){
            auto color=rgb(m.color);
            if(m.kind==Mark::Kind::box){
                RECT r{int(m.x),int(m.y),int(m.x+m.a),int(m.y+m.b)};
                SetDCBrushColor(dc,color);FillRect(dc,&r,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
            }else if(m.kind==Mark::Kind::line){
                auto pen=CreatePen(PS_SOLID,int(m.size),color);auto prev=SelectObject(dc,pen);
                MoveToEx(dc,int(m.x),int(m.y),nullptr);LineTo(dc,int(m.a),int(m.b));SelectObject(dc,prev);DeleteObject(pen);
            }else{
                auto font=CreateFontW(-int(m.size),0,0,0,m.size>=19?650:400,0,0,0,DEFAULT_CHARSET,
                    OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,L"Microsoft YaHei UI");
                auto prev=SelectObject(dc,font);SetTextColor(dc,color);
                TextOutW(dc,int(m.x),int(m.y),m.label.data(),int(m.label.size()));SelectObject(dc,prev);DeleteObject(font);
            }
        }
    };
    if(check){
        auto saveFrame=[&](const wchar_t* file){
            desk.update(0,load());draw();auto pixels=surface.image();
            platform::write_png(evidence/file,1536,864,pixels.rgba);
        };
        auto click=[&](Tool tool){
            auto it=std::find_if(desk.marks.begin(),desk.marks.end(),[&](const auto& m){return m.action==tool;});
            GE_REQUIRE(it!=desk.marks.end());
            platform::Input in{};in.x=int(it->x+it->a/2);in.y=int(it->y+it->b/2);in.pressed[VK_LBUTTON]=true;
            desk.input(in,1536,864);desk.update(0,load());draw();
        };
        saveFrame(L"airport.png");click(Tool::raise);GE_REQUIRE(desk.doc.layout().at(west).value==80);
        click(Tool::demo);saveFrame(L"review.png");click(Tool::deny);
        GE_REQUIRE(!desk.doc.preview()&&desk.doc.layout().at(west).value==80);
        click(Tool::demo);click(Tool::allow);GE_REQUIRE(desk.doc.layout().at(west).value==45);
        click(Tool::undo);click(Tool::redo);click(Tool::device);click(Tool::rangeUp);
        click(Tool::tiltDown);click(Tool::raise);click(Tool::save);click(Tool::pack);
        auto changed=desk.doc.layout();
        GE_REQUIRE(changed.at(radar).range==40&&changed.at(radar).tilt==-1&&changed.at(radar).value==1);
        GE_REQUIRE(changed==airport::read(path,false)&&changed==airport::read(desk.package,true));
        click(Tool::lower);click(Tool::load);GE_REQUIRE(desk.awaitingReload);click(Tool::load);
        GE_REQUIRE(desk.doc.layout()==changed);
        click(Tool::play);
        for(int i=0;i<100;++i){
            if(i==30||i==70)desk.reversed=!desk.reversed;
            desk.update(50000000,load());
        }
        click(Tool::play);auto tick=desk.meter.ticks();click(Tool::advance);
        GE_REQUIRE(desk.paused&&desk.meter.ticks()==tick+1);
        saveFrame(L"radar.png");
        std::cout<<"PASS airport native controls, review reject/apply, undo, redo, save, load, MJB import, single-step\n";
        return 0;
    }
    auto prev=std::chrono::steady_clock::now();
    while(window.poll()){
        auto now=std::chrono::steady_clock::now();
        auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(now-prev).count();prev=now;
        auto s=window.surface();
        if(!s.width||!s.height){window.wait_for_event();prev=std::chrono::steady_clock::now();continue;}
        desk.input(window.input(),s.width,s.height);
        desk.update(window.input().focused?uint64_t(ns):0,load());
        draw();
        HWND h=static_cast<HWND>(s.handle);
        HDC out=GetDC(h);
        double scale=std::min(s.width/1536.,s.height/864.);
        int w=int(1536*scale),height=int(864*scale);
        int x=(int(s.width)-w)/2,y=(int(s.height)-height)/2;
        SetStretchBltMode(out,HALFTONE);SetBrushOrgEx(out,0,0,nullptr);
        if(x||y){
            PatBlt(out,0,0,x,int(s.height),BLACKNESS);PatBlt(out,x+w,0,x+1,int(s.height),BLACKNESS);
            PatBlt(out,0,0,int(s.width),y,BLACKNESS);PatBlt(out,0,y+height,int(s.width),y+1,BLACKNESS);
        }
        StretchBlt(out,x,y,w,height,surface.dc,0,0,1536,864,SRCCOPY);
        ReleaseDC(h,out);
        std::this_thread::sleep_for(std::chrono::milliseconds(desk.paused?24:12));
    }
    return 0;
}catch(const std::exception& e){log(Level::error,e.what());return 1;}
