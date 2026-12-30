// The simulation grid is authoritative for banks, erosion, road state and water.
Geometry flood_landscape(){
    Builder b{{},{7711}};
    auto height=[](double x,double z){
        double edge=std::max({-x,x-64.,std::abs(z)-16.,0.});
        double bank=x<16?5.94:2.54;
        double h=std::max(0.,edge-2.);
        double road=std::min(1.,std::abs(x-44)*.25);
        return bank+road*h*(.5+.19*std::sin(x*.21+z*.17)+.14*std::sin(x*.52-z*.28))+
            std::min(1.,edge*.4)*(.36*std::sin(x*.94)+.41*std::cos(z*.45));
    };
    auto ground=[&](double x,double z){return Vec3{x,height(x,z),z};};
    for(int i=-40;i<104;i+=2) for(int j=-68;j<68;j+=2){
        if(i>=0 && i<64 && j>=-16 && j<16) continue;
        auto p=ground(i,j);
        Color c=p.y>14?0x7e827e:p.y>7?0x686d60:0x7a8a52;
        b.quad(p,ground(i+2,j),ground(i+2,j+2),ground(i,j+2),c*b.rng(.81,1.09),up);
    }
    for(int j=-16;j<16;++j) for(int x:{0,64}){
        auto a=ground(x,j),c=ground(x,j+1);
        b.quad(a,c,c-up*8,a-up*8,0x726751,{x? -1.:1.,0,0});
    }
    for(int i=0;i<64;++i) for(int side:{-1,1}){
        auto a=ground(i,16.*side),c=ground(i+1,16.*side);
        b.quad(a,c,c-up*8,a-up*8,0x6d6c52,{0,0,-1.*side});
    }
    for(int i=0;i<740;++i){
        auto x=b.rng(-27,94),z=b.rng(-56,49);
        if((x>-.4 && x<64.4 && std::abs(z)<16.4) || std::abs(x-44)<2.65 ||
           (z>16 && z<30 && x>30 && x<55)) continue;
        auto p=ground(x,z);
        auto h=b.rng(2.8,7.1);
        if(i%4==0) b.rock(p,{h*.59,h*.50,h*.55},0x6b706c,4,7,.24);
        else b.fir(p-up*.37,h,b.rng()<.13);
    }
    for(int i=0;i<22;++i){
        auto x=double(i*7-40),z=b.rng(-80,-55),height0=b.rng(19,44);
        Vec3 peak{x,height0,z};
        b.rock({x,6,z},{13.,height0-6,13.},0x606d73,6,10,.27);
        if(height0>29) b.rock(peak-up*7,{6.,7.,6.},0xc4cdd0,4,8,.23);
    }
    const Color concrete(0xabaa98),slate(0x344955),yellow(0xf6ac27),red(0xc24e29);
    auto house=[&](Vec3 p,double w,double tall,double d){
        b.box(p+up*tall*.5,{w,tall,d},concrete);
        b.box(p+up*(tall+.1),{w+.44,.25,d+.44},slate);
        for(int k=0;k<4;++k){
            b.box(p+Vec3{w*.51,tall*.58,d*(k-1.5)*.22},{.07,tall*.43,d*.17},0x254653);
            b.box(p+Vec3{w*(k-1.5)*.22,tall*.58,d*.51},{w*.16,tall*.43,.07},0x254653);
        }
        b.box(p+Vec3{.1,tall+.4,.2},{w*.42,.5,d*.37},0x647781);
    };
    // Dam shoulders, counterforts, service walk and motor housings.
    for(int side:{-1,1}){
        b.box({16.,3.05,side*10.5},{1.75,6.3,11.},concrete);
        b.box({16.,6.34,side*10.5},{2.1,.27,11.},slate);
        for(int k=0;k<=5;++k){
            double z=side*(5.22+2*k);
            b.box({17.18,3.,z},{.62,6.,.36},0x817f71,.12);
            b.box({16.83,6.96,z},{.09,1.1,.09},yellow);
        }
        for(double h:{6.78,7.31}) b.box({16.84,h,side*10.5},{.09,.078,11.},yellow);
        for(double offset:{2.13,5.2}){
            double z=side*offset;
            b.box({16.,4.,z},{1.85,8.4,.53},concrete);
            b.box({16.,8.24,z},{2.1,.17,.76},slate);
        }
        b.box({16.,9.52,2.12*side},{.66,3.3,.59},yellow);
        for(int j=0;j<4;++j) b.box({16.,8.6+j*.64,2.12*side},{.68,.19,.61},slate);
        b.rod({16,8.,5.2*side},{16.,11.,2.12*side},.13,.13,yellow,6);
        b.box({15.3,7.32,side*3.6},{.12,1.03,3.1},slate);
        b.box({16.,6.56,side*3.6},{1.85,.22,3.1},slate);
    }
    b.box({16.,11.25,0.},{1.08,.67,5.38},yellow);
    b.box({16.,11.68,0.},{.86,.28,2.16},slate);
    for(int k=-2;k<=2;++k) b.box({16.57,11.24,k*.7},{.06,.26,.39},slate);
    house({15.,6.44,-9.7},3.86,2.58,5.8);
    for(int i=0;i<3;++i) b.rod({15.,9.,-11.5+i*1.55},{15.,10.,-11.5+i*1.55},.14,.14,slate);
    b.rod({15.,9.,-12.1},{15.,13.,-12.1},.11,.04,slate);
    b.box({15,13.,-12.1},{.25,.27,.25},Color(0xff4433,.64));
    // Bridge spans the main bed and the optional relief channel.
    for(int side:{-1,1}){
        for(double z:{5.45,14.9}){
            b.box({44.,1.29,z*side},{3.42,2.65,.82},0x888b80);
            b.box({44.,2.56,z*side},{3.98,.41,1.18},concrete);
        }
        b.box({44.,2.65,side*11.},{3.76,.37,12.},slate);
        b.box({44.,2.78,side*23.},{3.78,.13,12.},0x4d5251);
        for(int k=6;k<=27;k+=2) b.box({44.,2.86,side*k*1.},{.073,.03,1.13},yellow);
        for(int t:{-1,1}) b.box({44.+t*1.76,3.14,side*11.},{.12,.49,12.},concrete);
        for(int k=0;k<5;++k){
            double x=45.95;
            b.box({x,1.5,side*(5.1+k*.12)},{.12,3.,.11},k%2?red:concrete);
        }
        for(int k=0;k<2;++k){
            double z=side*(5.18+k*1.6);
            b.rod({42.38,2.9,z},{42.38,5.6,z},.052,.045,slate);
            b.box({42.53,5.65,z},{.6,.14,.25},yellow);
        }
    }
    house({53.,2.59,-11.5},4.5,3.1,5.3);
    house({58.3,2.59,-12.4},3.35,2.2,3.5);
    b.box({54.8,2.6,-8.15},{11.4,.15,1.8},0x777970);
    for(double x:{20.,24.,30.,36.,40.,47.,52.,60.}){
        double z=-6.1;
        b.box({x,2.81,z},{.13,2.1,.15},0xeeeac9);
        for(int k=0;k<5;++k) b.box({x,2.08+.38*k,z},{.155,.16,.175},red);
    }
    return std::move(b.g);
}
Geometry flood_solids(const world::Flood& flood){
    Builder b{{},{2741}};
    auto& s=flood.state();
    auto& grid=flood.grid();
    auto d=grid.dx();
    b.g.vertices.reserve(grid.cells().size()*10);b.g.indices.reserve(grid.cells().size()*10);
    for(int j=0;j<grid.nz();++j) for(int i=0;i<grid.nx();++i){
        const auto& c=grid.at(i,j);
        double x=i*d,z=j*d-16,y=c.bed;
        Color color=y>1?(y>4?0x616a4c:y>2?0x8b9756:0x8b895f):y<-.025?0x825533:0xab9568;
        if(c.h>.02) color=color*.71;
        Vec3 a{x,y,z},u{d,0,0},v{0,0,d};
        b.quad(a,a+v,a+u+v,a+u,color*b.rng(.94,1.04),up);
        if(i>0){
            double gap=grid.at(i-1,j).bed-y;
            if(std::abs(gap)>.00001) b.quad(a,a+v,a+v+up*gap,a+up*gap,0x826d53,{gap,0,0});
        }
        if(j>0){
            double gap=grid.at(i,j-1).bed-y;
            if(std::abs(gap)>.00001) b.quad(a,a+u,a+u+up*gap,a+up*gap,0x8b7254,{0,0,gap});
        }
    }
    double lift=4.9*flood.gate();
    b.box({16.,2.76+lift,0.},{.48,5.55,4.},0x356879);
    for(int k=0;k<7;++k) b.box({16.3,.4+k*.785+lift,0.},{.21,.17,4.},0xf5ad26);
    for(int side:{-1,1}){
        b.box({16.37,2.72+lift,1.74*side},{.16,5.53,.17},0x274554);
        b.rod({16.,5.5+lift,side*1.54},{16.,11.,side*1.54},.066,.066,0x28333a);
        if(!s.breach) for(int k=0;k<3;++k)
            b.box({16.,.95+1.8*k,side*3.5},{1.18,1.75,2.95},0xa49d85);
        if(s.road){
            for(int k=0;k<12;++k)
                b.box({44.+(k-5.5)*.29,3.5,side*5.86},{.29,.4,.2},k%2?0xffefce:0xe82217);
            for(int t:{-1,1}){
                b.box({44.+1.38*t,3.43,side*5.86},{.15,1.18,.2},0x493833);
                b.box({44.+1.38*t,4.06,side*5.86},{.23,.25,.23},Color(0xff4c0a,.45));
            }
        }
    }
    if(!s.fracture){
        for(int i=0;i<10;++i){
            double z=i-4.5;
            b.box({44.,2.68,z},{3.7,.32,.98},0xa46839);
            b.box({44.,2.852,z},{.09,.028,.55},0xffda73);
            for(int side:{-1,1}){
                double x=44.+1.75*side;
                b.box({x,2.4,z},{.21,.36,1.},0x6c291d);
                b.box({x,3.98,z},{.13,.16,1.},0xeb6126);
                b.rod({x,i%2?2.7:4.,z-.5},{x,i%2?4.:2.7,z+.5},.087,.087,0xdd4826,6);
            }
        }
        for(int k:{-1,1}) b.box({44.,1.22,k*2.45},{1.68,2.46,1.1},0x797365);
    }
    for(auto& item:s.debris){
        if(item.id<2000) b.box(item.p,{1.2,1.47,2.39},0x9d9584,item.angle);
        else{
            b.box(item.p,{3.65,.31,.92},0x99562c,item.angle);
            b.box(item.p,{3.72,.19,.79},0xe74f25,item.angle);
        }
    }
    return std::move(b.g);
}
Geometry flood_surface(const world::Flood& flood){
    Builder b{{},{2121}};
    const auto& grid=flood.grid();double dx=grid.dx();
    b.g.vertices.reserve(6*grid.cells().size());b.g.indices.reserve(6*grid.cells().size());
    for(int j=0;j<grid.nz();++j) for(int i=0;i<grid.nx();++i){
        auto& c=grid.at(i,j);if(c.h<.008) continue;
        auto corner=[&](int x,int z){
            double y=0,count=0;
            for(int row=z-1;row<=z;++row) for(int col=x-1;col<=x;++col){
                if(col<0 || row<0 || col>=grid.nx() || row>=grid.nz()) continue;
                if((grid.x(col)<16)!=(grid.x(i)<16) && (!flood.state().breach || std::abs(grid.z(j))>=5)) continue;
                auto& q=grid.at(col,row);
                if(q.h<.008) continue;
                double level=q.bed+q.h;
                if(std::abs(level-c.h-c.bed)>1.1) continue;
                y+=level;count+=1;
            }
            return Vec3{dx*x,std::max(c.bed+.012,y/count)+.009,dx*z-16.};
        };
        Color params(0);params.r=c.h;params.g=c.qx/c.h;params.b=c.qz/c.h;params.a=c.s/c.h;
        b.quad(corner(i,j),corner(i,j+1),corner(i+1,j+1),corner(i+1,j),params,up);
    }
    return std::move(b.g);
}
