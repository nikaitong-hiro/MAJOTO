namespace {
constexpr unsigned steel=0x567390,porcelain=0xd4e1df,casing=0x243646,panel=0x0d1929;
constexpr unsigned orange=0xff9630,aqua=0x37e1cd,stable=0x8498a5;
Color lamp(unsigned rgb,double brightness=1){return Color(rgb,.4)*brightness;}
void arc(Builder& b,Vec3 p,Vec3 u,Vec3 v,double r,double line,Color color,double a=0,double end=2*pi,int sides=48){
    for(int i=0;i<sides;++i){
        double t=a+(end-a)*i/sides,w=a+(end-a)*(i+1)/sides;
        Vec3 x=u*cos(t)+v*sin(t),y=u*cos(w)+v*sin(w);
        b.quad(p+x*(r-line),p+x*(r+line),p+y*(r+line),p+y*(r-line),color,cross(u,v));
    }
}
constexpr Vec3 across{1,0,0},forward{0,0,1};
void plinth(Builder& b,double hw,double hd,Color top){
    b.box({0,-.33,0},{hw*2-.28,.38,hd*2-.28},panel);
    b.box({0,-.172,0},{hw*2-.22,.048,hd*2-.22},lamp(aqua,.66));
    b.box({0,-.075,0},{hw*2,.15,hd*2},top);
    for(int i:{-1,1}) for(int j:{-1,1}){
        const auto x=i*(hw-.16),z=j*(hd-.16);
        b.rod({x,.005,z},{x,.027,z},.058,.058,steel,8);
        b.box({x,.031,z},{.065,.008,.014},panel);
    }
}
void spectroscopy(Builder& b,const world::IsotopeLab& sim){
    auto& settings=sim.state().settings;
    auto out=sim.output();
    plinth(b,5.55,3.8,0x142636);
    const double scale=.705,source=-4.23,d=scale*settings.distance;
    const double t=sim.seconds();
    const auto intensity=std::min(1.,out.activity/300.);
    const double rx=source+d,sx=source+scale;
    // Map the detector response on the horizontal measurement plane.
    for(int col=-4;col<35;++col) for(int row=-13;row<=13;++row){
        const double x=col*.36,z=row*.36;
        auto m=sim.field(x,z);
        if(!m) continue;
        const double k=std::clamp(std::log(1+m/3.)*.295,0.,1.);
        Color cool(0x132b44),warm(k<.55?0x0d899c:0xffa342),c=cool;
        for(auto part:{&Color::r,&Color::g,&Color::b}){
            if(k<.55) c.*part+=(warm.*part-cool.*part)*k/.55;
            else c.*part=Color(0x0d899c).*part+(warm.*part-Color(0x0d899c).*part)*(k-.55)/.45;
        }
        const Vec3 center{source+x*scale,.009,z*scale},a{.119,0,0},r{0,0,.119};
        b.quad(center-a-r,center+a-r,center+a+r,center-a+r,c,up);
    }
    for(double r:{2.,4.,6.,8.,10.,12.}){
        auto a=asin(std::min(1.,3.37/(r*scale)));
        arc(b,{source,.016,0},across,forward,r*scale,.009,lamp(0x64aabf,.63),-a,a);
    }
    for(int i=-1;i<=1;i+=2){
        b.box({0,.035,i*3.56},{10.1,.04,.027},steel);
        b.box({0,.052,i*.48},{9.9,.08,.114},casing);
        b.box({0,.1,i*.48},{9.96,.036,.06},porcelain);
    }
    for(int i=0;i<=60;++i){
        const auto x=source+scale*i/5.;
        b.box({x,.036,3.56-(i%5==0?.16:.09)},{i%5==0?.041:.018,.025,i%5==0?.29:.1},i%5?steel:porcelain);
    }
    const Vec3 origin{source,1.23,0};
    b.rod({source,.03,0},{source,.29,0},.82,.78,casing,30);
    b.rod({source,.29,0},{source,.34,0},.73,.73,lamp(orange,.78),30);
    b.rod({source,.34,0},{source,.62,0},.68,.46,steel,30);
    b.rock(origin,{.335,.335,.335},lamp(0xffb331,.16+.97*intensity),9,18,0);
    for(int k=0;k<3;++k){
        auto n=k*1.046+.51*t;
        Vec3 u{cos(n),0,sin(n)};
        arc(b,origin,u,up,.55+k*.085,.017,k==1?porcelain:lamp(orange,.35+.55*intensity));
    }
    b.box({rx,.24,0},{.92,.29,1.47},casing);
    b.box({rx,.53,0},{.36,.59,.65},porcelain);
    for(int i=0;i<5;++i){
        auto c=Vec3{rx-.2+i*.17,1.23,0};
        double r=(i==1 || i==4)?.595:.52;
        b.rod(c,c+across*.17,r,r,i==2?lamp(aqua,.66):i%2?casing:porcelain,24);
    }
    b.rod({rx-.245,1.23,0},{rx-.202,1.23,0},.41,.41,lamp(aqua,.15+std::min(1.,out.signal*.105)),32);
    if(settings.shield){
        b.box({sx,1.1,0},{.117,2.19,1.6*scale},0x647887);
        for(double sign:{-1.,1.}){
            b.box({sx,1.12,sign*.8*scale},{.16,2.22,.065},lamp(orange,.75));
            b.box({sx,.19,sign*.75*scale},{.38,.31,.28},casing);
        }
        b.box({sx,2.2,0},{.18,.12,1.27},porcelain);
    }
    for(int k=0;k<13;++k){
        auto dir=Vec3{1,.24*cos(k*2.4)/d,.24*sin(k*2.4)/d};
        const double end=(settings.shield && k%4)?scale:d-.25;
        const double phase=fmod(k*.617+t*1.4,1.);
        if(k>12*intensity || intensity<.003) continue;
        double x=phase*end;
        b.rod(origin+dir*std::max(0.,x-.18),origin+dir*x,.007,.018,lamp(k%3?0xfee387:0xf07932),5);
    }
    // Meter uses the measured rate; its moving segments are not individual counts.
    b.box({1.8,1.06,-2.73},{5.34,2.11,.3},casing);
    b.box({1.8,1.08,-2.56},{5.08,1.79,.068},panel);
    int bars=std::clamp(int(std::log1p(out.signal)*7.15),0,32);
    for(int i=0;i<32;++i){
        const double h=.24+i*.035;
        b.box({-.49+i*.148,.46+h*.5,-2.5},{.10,h,.048},i<bars?lamp(i<22?aqua:orange,.82):Color(0x233b4b));
    }
    for(int k=0;k<9;++k)b.box({-.49+k*.583,.328,-2.51},{.05,.065,.05},steel);
}
void plant(Builder& b,const world::IsotopeLab& sim){
    plinth(b,6.26,4.26,0x5b727a);
    auto out=sim.output();
    const auto& s=sim.state();
    const double t=sim.seconds();
    const double load=std::clamp(out.power/42.,0.,1.);
    // Stylized industrial skyline. Visual size and placement are illustrative.
    b.box({0,.012,2.17},{12.3,.02,.96},casing);
    for(int i=-9;i<=9;++i)b.box({i*.65,.028,2.17},{.26,.01,.039},porcelain);
    for(int i=0;i<2;++i){
        Vec3 p{-4.34+2.7*i,0,-1.99};
        for(int j=0;j<16;++j){
            double a=2*pi*j/16.;
            Vec3 n{cos(a),0,sin(a)},v{-sin(a),0,cos(a)};
            for(int k:{1,-1})
                b.rod(p+n*1.12+v*(k*.21),p+n*.975+up*.58,.046,.046,0x96a6a6,5);
        }
        auto edge=[](double y){return .68+.077*(y-2.75)*(y-2.75);};
        for(int k=0;k<14;++k){
            const double y=.54+k*.24,h=y+.24;
            const auto col=(k==12?0xc46345:k==13?0xefe8dd:0xd0d9d8);
            for(int j=0;j<32;++j){
                const double a=2*pi*j/32.,c=2*pi*(j+1)/32.;
                Vec3 n{cos(a),0,sin(a)},m{cos(c),0,sin(c)};
                b.quad(p+n*edge(y)+up*y,p+n*edge(h)+up*h,p+m*edge(h)+up*h,p+m*edge(y)+up*y,
                    Color(col)*(j%2?.96:1.),n);
            }
        }
        arc(b,p+up*3.90,across,forward,edge(3.90),.053,porcelain);
        b.rod(p+up*3.50,p+up*3.51,.745,.74,panel,32);
        for(int j=0;j<26 && load>.02;++j){
            double v=fmod(.367*j+t*.29+.129*i,1.);
            double r=.32*(1.+.62*v)*std::sqrt(load);
            Vec3 q=p+Vec3{v*v*1.18+.33*cos(12.*j),3.69+v*2.36,.32*sin(j*5.)};
            b.rock(q,{r,r*.94,r},Color(0xd1e2e3,4.+v),5,10,.07);
        }
    }
    auto hall=[&](Vec3 p,Vec3 size,unsigned walls,int levels,int n){
        b.box(p+up*(.5*size.y),size,walls);
        b.box(p+up*size.y,{size.x+.10,.105,size.z+.125},porcelain);
        b.box(p+up*.16,{size.x+.04,.32,size.z+.04},0x526474);
        for(int j=0;j<levels;++j) for(int i=0;i<n;++i){
            auto x=(i+.5)*size.x/n-size.x*.5,y=size.y-.34-.47*j;
            auto c=i%7==1 || load<.05?Color(0x243544):lamp(0xf9d697,.43+.57*load);
            b.box(p+Vec3{x,y,.50*size.z},{size.x/n-.084,.19,.04},c);
            if(i%2==0) b.box(p+Vec3{x*.60,y,-.50*size.z},{size.x/n*.52,.19,.04},c);
        }
        for(int j=-1;j<=1;j+=2)for(int k=0;k<6;++k){
            b.box(p+Vec3{j*size.x*.5,.50*size.y,(k-2.5)*size.z/6},{.076,size.y,.075},0xa3adab);
        }
    };
    hall({1.19,0,-1.51},{3.36,3.01,2.52},0xcb8058,3,10);
    hall({.27,0,.77},{6.26,1.34,1.59},0xb86241,2,20);
    hall({4.20,0,-1.74},{2.22,1.63,1.85},0x7b95a1,2,7);
    for(int j=0;j<2;++j){
        Vec3 p{2.57+j*.54,0,-2.58};
        for(int i=0;i<12;++i)
            b.rod(p+up*(i*.41),p+up*((i+1)*.41),.184-.007*i,.177-.007*i,
                i>=7 && i%2?0xd65d38:0xe3e5cf,14);
        b.rock(p+up*4.94,{.056,.056,.056},lamp(0xff6833),4,6,0);
    }
    for(int i=0;i<8;++i){
        auto p=Vec3{-2.3+.74*i,1.49,.75};
        b.box(p,{.42,.19,.63},0x9baeb4);
        b.rod(p+up*.09,p+up*.118,.15,.15,0x344855,12);
    }
    for(int k:{-1,1}){
        auto p=Vec3{-4.24,0,.17+.36*k};
        auto a=p+up*.88,c=a+across*1.58;
        b.rod(p,a,.13,.13,steel,12);b.rod(a,c,.13,.13,0xbec8c1,12);
        b.rod(c,c-up*.88,.13,.13,steel,12);
        if(s.settings.cooling){
            auto q=a+across*fmod(t*.94+k*.3+2.,1.5);
            b.rod(q,q+across*.085,.143,.143,lamp(0x34ccdf),12);
        }
    }
    // Distribution bus, consumer lights and heat gauge read the running energy model.
    for(int i=0;i<3;++i){
        Vec3 p{5.06,0,1.25-i*2.21};
        for(int j:{-1,1}){
            b.rod(p+across*(.34*j),p+up*2.82+across*(.046*j),.045,.026,0x343f52);
            for(int k=0;k<5;++k)b.rod(p+up*(.47*k)+across*(.33*j*(1.-.15*k)),
                p+up*(.47*(k+1))-across*(.33*j*(.85-.15*k)),.018,.018,0x3a4b51,4);
        }
        for(auto y:{1.94,2.49}){
            b.box(p+up*y,{1.54,.09,.11},0x445565);
            for(int j:{-1,1}){
                auto q=p+up*y+across*(.74*j);
                b.rod(q,q+up*.12,.048,.048,0xbbcfcb,6);
                auto point=[&](double z){return q+Vec3{0,.12-.76*z*(1.-z),-2.21*z};};
                if(i<2)for(int k=0;k<6;++k)
                    b.rod(point(k/6.),point((k+1)/6.),.013,.013,0x232d3e,4);
            }
        }
    }
    for(int j=0;j<15;++j){
        double x=-5.42+.74*j;
        b.box({x,.105,3.49},{.68,.21,.77},panel);
        b.box({x,.22,3.49},{.61,.03,.58},j<load*15?lamp(aqua,.76):Color(steel));
    }
    b.box({1.21,3.12,-.76},{2.98,.09,.59},panel);
    for(int i=0;i<14;++i)b.box({-.12+i*.2,3.2,-.78},{.159,.12,.42},
        i<out.afterheat*14./16.?lamp(orange):Color(steel));
    for(int i=0;i<19;++i){
        Vec3 p{-5.97+i*.64,0,i<4?1.58:-3.79};
        double h=.56+b.rng(0,.46);
        b.rod(p,p+up*(h*.44),.047,.036,0x684733);
        b.rod(p+up*(h*.22),p+up*h,.29,.012,i%2?0x276855:0x368063,8);
    }
}
void population(Builder& b,const world::IsotopeLab& sim){
    const auto t=sim.seconds();
    const Vec3 center{-2.95,1.78,0};
    // 512 equal-weight sample markers on a tilted observation plane, one per nucleus.
    // Flashes are keyed to actual sampled transition times, not a frame timer.
    auto hue=[](unsigned phase){return phase==0?orange:phase==1?aqua:stable;};
    const auto vertical=Vec3{0,.958,-.286},normal=cross(across,vertical);
    const auto board=Vec3{2.52,1.5,0};
    const double dx=.214,dy=.29;
    auto boardPos=[&](double i,double j){return board+across*(dx*(i-15.5))+vertical*(dy*(7.5-j));};
    const auto corner=boardPos(-1,-1);
    auto u=across*(33*dx),v=vertical*(-17*dy);
    b.quad(corner,corner+u,corner+u+v,corner+v,panel,normal);
    for(auto x:{corner,corner+v}) b.rod(x,x+u,.024,.024,steel,5);
    for(auto x:{corner,corner+u}) b.rod(x,x+v,.024,.024,steel,5);
    for(int j=0;j<4;++j)for(int i=0;i<8;++i){
        auto p=boardPos(i*4-.4,j*4-.5);
        b.rod(p,p+across*.122,.009,.009,steel,4);
    }
    double newest=-1;unsigned focus=0;
    for(unsigned i=0;i<sim.size;++i){
        auto a=sim.sample(i);
        auto col=hue(a.phase);
        auto p=boardPos(i%32,i/32);
        double when=a.phase==2?a.second:a.first;
        const bool recent=a.phase && (t-when)<.16;
        if(a.phase && when>newest){newest=when;focus=i;}
        const double r=recent?.093:.074;
        b.rock(p+normal*.11,{r,r,r},recent?lamp(col):Color(col)*1.25,3,6,0);
        if(recent){
            double f=(t-when)/.16;
            b.rod(p+normal*.18,p+normal*(.191+f*.45),.015,.008,lamp(col),5);
        }
    }
    auto sample=sim.sample(focus);
    auto highlighted=boardPos(focus%32,focus/32)+normal*.21;
    arc(b,highlighted,across,vertical,.113,.012,lamp(0xffffff),0,2*pi,14);
    // Magnified symbolic nucleus of the latest transformed sample.
    const unsigned color=hue(sample.phase);
    for(int layer=-2;layer<=2;++layer) for(int a=-2;a<=2;++a) for(int j=-2;j<=2;++j){
        Vec3 rel{(a+.5*(j&1))*.568,layer*.514,(j+.48*(layer&1))*.514};
        if(math::length(rel)>1.15) continue;
        auto n=math::Quaternion::axis_angle({.17,1,.18},fmod(.27*t,2*pi)).rotate(rel);
        b.rock(center+n,{.317,.317,.317},(layer+a+j)%2?Color(color):Color(0x9ba8bb),7,12,0);
    }
    for(int i=0;i<3;++i){
        double ang=i*pi/3.+.17;
        Vec3 a=across*cos(ang)+up*sin(ang),n=up*cos(ang)-across*sin(ang);
        auto axis=forward*.85+n*.53;
        arc(b,center,a,axis,2.09+i*.134,.012,Color(0x406177),0,2*pi,90);
        arc(b,center,a,axis,2.09+i*.134,.022,lamp(color,.72),.22,.49,9);
    }
    if(newest>=0){
        auto p=boardPos(focus%32,focus/32);
        auto k=p+normal*.46;
        b.rod(p+normal*.23,k,.008,.008,lamp(color,.65),4);
        Vec3 q{-.99,k.y,k.z};
        b.rod(k,q,.008,.008,lamp(color,.65),4);
        for(unsigned j=0;j<sim.size;++j){
            auto a=sim.sample(j);
            if(!a.phase) continue;
            double dt=t-(a.phase==1?a.first:a.second);
            if(dt>.20) continue;
            double phi=2.4*j;
            Vec3 dir{std::cos(phi),std::sin(phi),.18*sin(7*phi)};
            b.rod(center+dir*(1.25+dt*4),center+dir*(1.49+dt*5),.012,.024,lamp(hue(a.phase)),5);
        }
    }
    // Macro fractions along the front. Sample counts remain visible on the panel.
    const auto& m=sim.state().material;
    double previous=-5.7;
    for(auto [f,c]:{std::pair{m.parent,orange},{m.daughter,aqua},{m.stable,stable}}){
        double width=11.4*f/world::nuc::initial;
        if(width>.002)b.box({previous+width*.5,-1.04,.71},{width,.084,.092},lamp(c,.80));
        previous+=width;
    }
}
void transformations(Builder& b,const world::IsotopeLab& sim,world::Bench bench){
    const auto frame=sim.reaction(bench);
    const bool split=bench==world::Bench::fission;
    plinth(b,5.8,1.9,0x132734);
    b.box({0,1.85,-.53},{11.,3.68,.13},panel);
    for(int i=0;i<8;++i)for(int j=0;j<6;++j){
        const auto& cue=frame.events[j*8+i];
        const Vec3 center{(i-3.5)*1.31,3.35-j*.59,0.};
        b.box(center+Vec3{0.,0.,-.42},{1.26,.55,.05},cue.changed?0x183b45:0x263146);
        const double phase=cue.progress;
        auto bead=[&](Vec3 v,double r,unsigned c){
            b.rock(center+v,{r,r,r},lamp(c,.88),7,10,0);
        };
        if(split){
            if(!cue.changed)bead({0,0,0},.213,orange);
            else{
                const double x=.12+.72*(phase-.5);
                for(int side:{-1,1})bead({side*x,.08*side,.02},.143,aqua);
            }
        }else{
            if(cue.changed)bead({0,0,0},.20,aqua);
            else for(int side:{-1,1})for(int level:{-1,1}){
                bead({side*(.46-.68*phase),level*.115,.035*side*level},.094,orange);
            }
        }
        if(phase>.5&&phase<.69)
            arc(b,center,across,{0,1,0},.16+.57*(phase-.5),.012,lamp(0xffebae),0.,2.*pi,20);
    }
    for(unsigned j=0;j<physics::exhibit::slots;++j)
        b.box({(double(j)-23.5)*.22,.07,1.05},{.18,.065,.56},lamp(j<frame.released?aqua:steel));
}
void marker_board(Builder& b,const world::IsotopeLab& sim){
    const auto& cfg=sim.state().settings;
    const auto stream=sim.markers();
    plinth(b,5.6,2.3,0x192c39);
    const double end=1.2+.3*unsigned(cfg.distance-2.);
    b.box({-4.77,1.9,0},{.24,2.,1.1},casing);
    b.box({-4.63,1.9,0},{.06,1.42,.71},lamp(orange));
    if(cfg.shield)b.box({-1.,1.075,0.},{.06,2.15,1.12},steel);
    b.box({end+.08,1.9,0.},{.14,2.2,1.06},lamp(aqua,.65));
    for(int k=0;k<11;++k)b.box({1.2+.3*k,.022,1.63},{.04,.04,.15},steel);
    using Status=physics::exhibit::Marker::Status;
    for(const auto& p:stream.markers){
        const Vec3 to{p.x,p.y,p.z};
        Vec3 from{-4.55,1.9+(p.y-1.9)*.105/(.105+.023*(p.x+4.6)),p.z};
        if(p.x>from.x+.06)b.rod(from,to,.007,.007,0x446787,4);
        const auto color=p.status==Status::blocked?orange:p.status==Status::observed?aqua:
            p.status==Status::missed?stable:0xfbeaaf;
        b.rock(to,{.064,.064,.064},lamp(color),6,8,0);
    }
}
}
Geometry isotope_geometry(const world::IsotopeLab& sim,world::Bench bench){
    Builder b{{},{78165}};
    switch(bench){
    case world::Bench::detector: spectroscopy(b,sim);break;
    case world::Bench::generator: plant(b,sim);break;
    case world::Bench::fission:
    case world::Bench::fusion: transformations(b,sim,bench);break;
    case world::Bench::transport: marker_board(b,sim);break;
    case world::Bench::micro: population(b,sim);break;
    }
    return std::move(b.g);
}
