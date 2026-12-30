#include "Renderer/Geometry.hpp"
#include <cmath>
#include <numbers>
#include <algorithm>

namespace ge::render {
namespace {
using math::Vec3;
using math::unit;
using math::cross;
constexpr double pi=std::numbers::pi;
constexpr Vec3 up{0,1,0};
struct Random {
    unsigned s;
    double operator()(double a=0,double b=1){
        s=1664525u*s+1013904223u;
        return a+(b-a)*double(s>>8)/16777216.0;
    }
};
struct Color {
    double r,g,b,a;
    Color(unsigned hex,double alpha=1):r(double((hex>>16)&255)/255),g(double((hex>>8)&255)/255),
        b(double(hex&255)/255),a(alpha){}
    Color operator*(double d) const{
        Color c=*this;c.r*=d;c.g*=d;c.b*=d;return c;
    }
};
struct Builder {
    Geometry g;
    Random rng;
    void tri(Vec3 a,Vec3 b,Vec3 c,Color col,Vec3 hint=up) {
        auto n=math::triangle_normal(a,b,c);
        if(!n) return;
        if(math::dot(*n,hint)<0) *n=*n*(-1);
        for(Vec3 v:{a,b,c}){
            g.indices.push_back(unsigned(g.vertices.size()));
            g.vertices.push_back({{float(v.x),float(v.y),float(v.z)},{float(n->x),float(n->y),float(n->z)},
                {float(col.r),float(col.g),float(col.b),float(col.a)},
                {float(v.x*.7+v.y*.3),float(v.z*.8+v.y*.6)}});
        }
    }
    void quad(Vec3 a,Vec3 b,Vec3 c,Vec3 d,Color col,Vec3 hint) {
        tri(a,b,c,col,hint);tri(c,d,a,col,hint);
    }
    void box(Vec3 p,Vec3 size,Color col,double turn=0) {
        Vec3 i{cos(turn)*size.x*.5,sin(turn)*size.x*.5,0};
        Vec3 j{-sin(turn)*size.y*.5,cos(turn)*size.y*.5,0};
        Vec3 k{0,0,size.z*.5};
        auto face=[&](Vec3 u,Vec3 v,Vec3 w){
            for(int t:{-1,1}){
                Vec3 o=p+w*t;
                quad(o-u-v,o+u-v,o+u+v,o-u+v,col,w*t);
            }
        };
        face(i,j,k);face(j,k,i);face(k,i,j);
    }
    void rod(Vec3 a,Vec3 b,double ra,double rb,Color color,int sides=7,double phase=0) {
        auto axis=unit(b-a);
        if(!axis) return;
        auto x=unit(cross(*axis,std::abs(axis->y)<.8?up:Vec3{0,0,1})).value();
        auto y=cross(*axis,x);
        auto ray=[&](int i){double t=phase+2*pi*i/sides; return x*cos(t)+y*sin(t);};
        auto u=ray(0);
        for(int i=1;i<=sides;++i){
            auto v=ray(i);
            auto tone=color*(.90+.10*sin(i*8.1));
            quad(a+u*ra,a+v*ra,b+v*rb,b+u*rb,tone,u+v);
            if(rb>0) tri(b,b+u*rb,b+v*rb,color,*axis);
            if(ra>0) tri(a,a+u*ra,a+v*ra,color,*axis*(-1));
            u=v;
        }
    }
    void rock(Vec3 center,Vec3 r,Color color,int bands=3,int sides=7,double rough=.12){
        std::vector<Vec3> row(sides+1,center-up*r.y),next(sides+1);
        for(int j=1;j<=bands;++j){
            double phi=pi*(double(j)/bands-.5);
            for(int i=0;i<sides;++i){
                double theta=2*pi*(i+.37*(j%2))/sides;
                auto k=rng(1-rough,1.0);
                auto p=Vec3{cos(theta)*cos(phi)*r.x*k,sin(phi)*r.y*k,sin(theta)*cos(phi)*r.z*k};
                next[i]=j==bands?center+up*r.y:center+p;
            }
            next[sides]=next[0];
            for(int i=0;i<sides;++i){
                auto hint=(row[i]+row[i+1]+next[i]+next[i+1])*.25-center;
                tri(row[i],row[i+1],next[i],color*rng(.89,1.14),hint);
                tri(next[i],row[i+1],next[i+1],color*rng(.89,1.14),hint);
            }
            row.swap(next);
        }
    }
    void fir(Vec3 p,double h,bool autumn) {
        Color leaf=autumn ? (rng()>.5?0xe49c33:0xd46228) : (rng()>.4?0x1c553d:0x32664c);
        leaf.a=2;
        double w=rng(.14,.23)*h;
        rod(p,p+up*(.83*h),.033*h,.013*h,0x694532,5);
        double phase=rng(0,pi);
        auto local=rng;
        const int layers=length(p)<48?8:5;
        for(int j=0;j<layers;++j){
            double t=double(j)/layers;
            Vec3 a=p+up*(h*(.17+.79*t));
            Vec3 b=p+up*(h*std::min(1.,.5+.62*t));
            double radius=w*(1-.83*t);
            auto tone=leaf*(.62+.62*t);
            rod(a,b,radius*.72,0,tone,7,phase+j*.5);
            for(int k=0;k<10;++k){
                auto angle=phase+j*2.4+k*.6283+local(-.18,.18);
                Vec3 out{cos(angle),0,sin(angle)},right=cross(up,out);
                Vec3 tip=a+out*(radius*local(.74,1.23))-up*(h*local(.006,.082));
                Vec3 root=a+up*(radius*.62);
                auto branch=tone*local(.73,1.31);
                auto fan=a+out*(radius*.43)+up*local(-.04,.06);
                tri(root,tip,fan-right*(radius*.30),branch,out+up);
                tri(root,tip,fan+right*(radius*.30),branch*1.15,out+up);
                if(layers==8){
                    for(int s:{-1,1}){
                        Vec3 end=tip+right*(radius*.205*s)-out*(radius*.21);
                        tri(fan,root,end,branch*.95,out+up);
                    }
                }
            }
        }
    }
    void bridge(Color wood,Part part,bool reinforced){
        const bool mid=part==Part::span;
        Color metal=0x344952, rope=0xc59359, dark=0x763d25;
        if(reinforced){
            dark=0x273d51;rope=0xe6a739;
            for(int side:{-1,1}){
                double z=side*1.65;
                for(int i=-10;i<10;++i){
                    if((i>=-3 && i<3)!=mid) continue;
                    double x=i*.8;
                    box({x+.4,-.86,z},{.8,.16,.18},metal);
                    box({x+.4,-.06,z},{.8,.15,.18},metal);
                    rod({x,-.06,z},{x+.8,-.86,z},.072,.072,wood,6);
                    rod({x,-.86,z},{x+.8,-.06,z},.072,.072,wood,6);
                    box({x,-.45,z},{.09,.88,.14},metal);
                    box({x,-.84,z},{.2,.21,.23},0xe2a43a);
                }
            }
        }
        for(int i=-20;i<20;++i){
            double x=.4*(i+.5);
            if((std::abs(x)<2.4)!=mid) continue;
            box({x,.13,0},{.38,.18,3.6+rng(-.04,.07)},wood*rng(.86,1.14));
            for(int sign:{-1,1}){
                box({x,.23,1.32*sign},{.062,.025,.062},metal);
                if(i%3==0) box({x,-.1,0},{.19,.21,3.92},dark);
            }
        }
        auto cable=[](double x,double s){
            return Vec3{x,1.44+3.44*std::pow(std::abs(x)/7,2),s*1.75};
        };
        for(int s:{-1,1}){
            double z=1.75*s;
            for(int i=-14;i<14;++i){
                double x=i*.5;
                if((std::abs(x+.25)<2.5)!=mid) continue;
                rod(cable(x,s),cable(x+.5,s),.071,.071,metal,7);
                rod({x,1.34,z},{x+.5,1.34,z},.057,.057,rope);
                if(i%2==0){
                    rod({x,.04,z},cable(x,s),.036,.036,metal,5);
                    box({x,1.31,z},{.13,.14,.13},dark);
                    box({x,.46,z},{.12,.98,.12},wood);
                }
            }
            if(mid){
                box({0,-.08,z*.84},{4.8,.28,.24},dark);
                continue;
            }
            for(int end:{-1,1}){
                double x=end*7.;
                box({end*5.2,-.08,z*.84},{5.6,.28,.24},dark);
                box({x,-.7,z},{1.18,1.74,1.13},0x676368);
                box({x,2.41,z},{.41,5.45,.41},wood*.85);
                for(double y:{.46,1.43,3.91,4.72,5.12})
                    box({x,y,z},{.48,.16,.48},metal);
                box({x,5.3,z},{.57,.21,.57},dark);
                box({x,5.53,z},{.32,.37,.32},Color(0xffb440,.6));
                box({x,5.77,z},{.48,.1,.48},metal);
                rod({x,5.82,z},{x,6.08,z},.33,0,metal,4,pi/4);
                rod(cable(x,s),{end*10.,.22,z},.077,.077,metal);
                box({end*10.,.33,z},{.4,.96,.4},metal);
                rod({x,-1,z},{end*4.,-.17,z},.14,.14,dark,6);
                for(int j=0;j<4;++j){
                    double y=4.6-j*.83;
                    Vec3 a{x+end*(.24+j*.52),y,z};
                    tri(a,a+Vec3{end*.43,-.68,0},a+Vec3{end*.07,-.86,.12},
                        j%2?0xe34825:0xffb435,{0,0,1});
                }
            }
            box({s*7.,5.05,0},{.34,.25,4.4},wood);
            for(int end:{-1,1})
                rod({s*7.,4.25,end*1.75},{s*7.,5.03,end*1.31},.13,.13,dark,5);
        }
    }
    void sign(Color red){
        box({0,.84,0},{.15,1.8,.15},0x643b25);
        box({0,1.8,0},{1.22,.44,.12},red);
        box({0,1.8,.07},{.64,.092,.03},0xffefb0);
        for(double s:{-1.,1.}) box({.22,1.8+s*.076,.07},{.26,.08,.035},0xffefb0,-.68*s);
        box({0,2.06,0},{1.32,.1,.21},0x52332a);
    }
    void barrier(){
        for(int sign:{-1,1}){
            double x=sign*4.9;
            for(int side:{-1,1}) {
                double z=side*1.3;
                box({x,.97,z},{.16,1.5,.16},0x542c24);
                box({x,1.8,z},{.28,.23,.28},Color(0xff3210,.6));
            }
            for(int j=0;j<12;++j) box({x,1.22,(j-5.5)*.27},{.19,.38,.27},j%2?0xec381b:0xfff4c4);
        }
    }
    void valley(Color grass) {
        constexpr double water=-3.4;
        quad({-15,-5.8,-160},{17,-5.8,-160},{17,-5.8,140},{-15,-5.8,140},0x31545a,up);
        // Distant ridgelines, with separate snow caps matching each mountain's slope.
        for(int j=0;j<3;++j) for(int i=0;i<24;++i){
            double a=(i+j*.27)*pi/12;
            double dist=64+j*42+rng(0,18);
            double h=rng(14,35)+j*11;
            auto bottom=Vec3{cos(a)*dist,-12,sin(a)*dist};
            auto peak=bottom+Vec3{rng(-12,12),h,rng(-9,9)};
            double w=rng(18,30)+j*4;
            rod(bottom,peak,w,0,j?0x627487:0x496668,9);
            if(h>35) {
                auto t=rng(.22,.42);
                rod(peak+(bottom-peak)*t,peak+up*.15,w*t+.11,0,0xe5eced,9);
            }
        }
        // Western ledge ends at the launch point of the boulder.
        for(int i=0;i<7;++i){
            Vec3 top{-9.65-i*1.28,4.95+i*.26,0};
            rod(top-up*3,top-up*.08,2.2,1.52,0x855f49,8);
            rod(top-up*.21,top,1.55,1.5,0xc7955e,8);
        }
        for(int sign:{-1,1}){
            auto edge=[&](double z){return 1+sign*(7.2+std::min(1.,std::abs(z)*.12)*(1.9*sin(.28*z+sign)+1.2*cos(.62*z)));};
            auto height=[&](double u,double z){
                double t=std::clamp((std::abs(z)-2.6)*.21,0.,1.);
                double slope=std::max(0.,u-1.2)*.16;
                return 3.16+slope+t*(sin(.23*z+u*.17)+1.1*cos(u*.32-z*.19)+std::min(6.,std::abs(z)*.14));
            };
            auto pos=[&](double u,double z){return Vec3{edge(z)+sign*u,height(u,z),z};};
            for(int row=-46;row<46;++row){
                double z=row*1.8;
                auto e=pos(0,z),f=pos(0,z+1.8);
                quad(e,f,f-up*27,e-up*27,0x60535a,{double(-sign),0,0});
                double r=rng(1.1,2.1);
                auto cliff=e+Vec3{.23*sign,-.19,.18};
                auto base=cliff-up*11+Vec3{double(-sign)*.6,0,.3};
                Color basalt=(rng()>.5?0x765f4f:0x746c63);
                rod(base,cliff,r*1.6,r,basalt,7,z);
                rod(cliff-up*.36,cliff+up*.07,r*1.06,r,grass*rng(.8,1.03),7,z);
                if(std::abs(z)<43){
                    Random detail{unsigned(row+73)*17521u};
                    auto saved=rng;
                    for(int k=0;k<9;++k){
                        Vec3 point=cliff+Vec3{-sign*detail(.8,1.68),-detail(.46,7),detail(-.75,.75)};
                        rock(point,{detail(.5,1.19),detail(.45,1.47),detail(.91,2.1)},basalt*detail(.74,1.22),4,7,.29);
                    }
                    rng=saved;
                }
                for(int i=0;i<2;++i){
                    auto q=cliff+Vec3{-sign*rng(.6,1.82),rng(-5.4,-.72),rng(-.72,.72)};
                    rod(q-up*8,q,1.4,.84,basalt*rng(.72,1.05),6);
                    if(rng()<.56) rod(q-up*.15,q+up*.04,.88,.81,grass*.8,6);
                }
                for(int j=0;j<24;++j){
                    double u=j*2.;
                    auto a=pos(u,z),b=pos(u+2,z),c=pos(u+2,z+1.8),d=pos(u,z+1.8);
                    Color terrain=std::abs(z+.9)<2?(j<5?Color(0xc19460):Color(0xa88461)):grass;
                    tri(a,b,c,terrain*rng(.87,1.05));tri(c,d,a,terrain*rng(.87,1.05));
                }
                if(std::abs(z)>3 && std::abs(z)<38){
                    for(int i=0;i<2;++i){
                        auto p=pos(rng(-.6,2.1),z+rng(-.7,.7));
                        if(p.z<5 || sign<0) rock(p,{1.2,rng(.23,1.3),.9},0x796e67);
                    }
                }
                if(std::abs(z)<38){
                    auto b=Vec3{edge(z)-sign*rng(1.9,4.3),water+rng(-.46,.04),z};
                    double radius=rng(.27,1.06);
                    rock(b,{radius,.8*radius,radius},0x524e54);
                    for(int k=0;k<4;++k){
                        auto v=b+Vec3{rng(-radius,radius),water+.025-b.y,rng(0,1.8)};
                        box(v,{rng(.02,.16),.022,rng(.24,1.92)},0x9bcfca);
                    }
                }
            }
            Random plants{sign>0?51328u:31321u};
            for(int j=0;j<2600;++j){
                double z=plants(-22,16),u=plants(.05,9);
                if(std::abs(z)<2.15) continue;
                auto anchor=pos(u,z)-up*.04;
                for(int k=0;k<7;++k){
                    auto base=anchor+Vec3{plants(-.18,.18),0,plants(-.16,.16)};
                    Vec3 edge_dir{plants(-.027,.027),0,plants(-.022,.022)};
                    auto tip=base+Vec3{plants(-.07,.07),plants(.14,.38),plants(-.11,.13)};
                    tri(base-edge_dir,base+edge_dir,tip,Color(plants()<.27?0xd0ad58:0x709339,2)*plants(.65,1.27),up);
                }
            }
            for(int i=0;i<480;++i){
                double z=rng(-65,52),u=rng(.45,31);
                if(std::abs(z)<3.6 || (z>2 && z<25 && u<10) || (z<0 && z>-7 && u<4)) continue;
                auto p=pos(u,z)-up*.34;
                auto h=rng(2.3,7.8);
                if(z>0 && u<4) h*=.5;
                fir(p,h,rng()<.16);
            }
            for(int i=0;i<200;++i){
                double z=rng(-13,12);
                if(std::abs(z)<2.1) continue;
                auto p=pos(rng(0,8),z);
                rock(p,{.31,.23,.29},rng()<.22?0xf5b634:0x78932b,4,6);
            }
        }
    }
};
}
Geometry build(const scene::Record& object,const assets::Asset& mat,Part part){
    Builder b{{},{mat.seed}};
    Color c=mat.color;
    using enum scene::Kind;
    if(part==Part::water){
        constexpr double y=-3.4;
        b.quad({-15,y,-160},{17,y,-160},{17,y,140},{-15,y,140},0xffffff,up);
    }else if(part==Part::collision){
        if(object.kind==boulder) b.rock({},{.5,.5,.5},0xffffff,10,16,0);
        else b.box({},{1,1,1},0xffffff);
    }else switch(object.kind){
        case valley: b.valley(c);break;
        case bridge:
            if(part==Part::barrier) b.barrier();else b.bridge(c,part,mat.id==15001 && mat.name=="Reinforced deck");
            for(auto& v:b.g.vertices){
                v.position[0]/=16; v.position[1]/=.44f; v.position[2]/=3.6f;
                v.normal[0]*=16; v.normal[1]*=.44f; v.normal[2]*=3.6f;
            }
            break;
        case boulder: b.rock({},{.5,.5,.5},c,13,24,.084);break;
        case sign: b.sign(c);break;
        case pier:
            b.box({},{.74,.91,.82},c);
            b.box({0,.45,0},{1,.10,1},c*1.22);
            b.box({0,-.44,0},{1,.12,1},c*.81);
            for(int j=0;j<5;++j) b.box({0,-.32+.16*j,0},{.755,.018,.84},c*.72);
            break;
        case fragment: b.box({},{1,1,1},c);break;
    }
    return std::move(b.g);
}
CharacterMesh ranger(){
    using namespace animation;
    Builder b{{},{1895}};CharacterMesh result;
    auto bind=[&](Bone bone,Bone other=count,double seam=0){
        while(result.weights.size()<b.g.vertices.size()){
            auto& v=b.g.vertices[result.weights.size()];
            Skin w;w.joints[0]=bone;
            if(other!=count){
                auto mix=.46*std::clamp(1-std::abs(v.position[1]-seam)/.095,0.,1.);
                w.joints[1]=other;w.weights[1]=mix;w.weights[0]=1-mix;
            }
            result.weights.push_back(w);
        }
    };
    constexpr unsigned boot=0x372e2a,pants=0x334959,coat=0xd75823,trim=0xffad2f,skin=0xbb7550,pack=0x255655;
    b.rock({0,.973,0},{.149,.125,.213},pants,6,12,0);
    b.rod({0,1.012,0},{0,1.073,0},.187,.178,boot,12);
    bind(pelvis,chest,1.05);
    b.rock({0,1.265,0},{.153,.286,.228},coat,10,16,0);
    b.rod({0,1.03,0},{0,1.25,0},.178,.17,coat,14);
    b.box({.165,1.222,0},{.013,.356,.016},trim);
    b.rod({0,1.451,0},{0,1.526,0},.155,.127,trim,12);
    b.box({-.186,1.31,0},{.184,.408,.325},pack);
    b.box({-.278,1.245,0},{.067,.186,.255},0x407977);
    b.rod({-.203,1.514,-.181},{-.203,1.514,.181},.072,.072,0x56655c,12);
    for(int sign:{-1,1}){
        b.box({-.256,1.51,.109*sign},{.049,.145,.029},boot);
        b.rod({.122,1.406,.135*sign},{-.174,1.521,.125*sign},.031,.033,pack,8);
    }
    bind(chest,pelvis,1.04);
    b.rock({.035,1.637,0},{.13,.16,.121},skin,10,16,0);
    b.rock({-.014,1.66,0},{.116,.146,.125},0x3d291f,8,12,0);
    b.rock({.16,1.619,0},{.026,.026,.023},skin,4,6,0);
    b.box({.162,1.574,0},{.009,.009,.051},0x632c27);
    for(int sign:{-1,1}){
        b.rock({.027,1.625,.123*sign},{.023,.036,.018},skin,4,6,0);
        b.rock({.153,1.657,.051*sign},{.011,.014,.013},0x302315,4,6,0);
        b.box({.151,1.683,.052*sign},{.014,.009,.05},0x422920);
    }
    b.rock({.009,1.738,0},{.151,.093,.15},0xc23d14,8,16,0);
    b.rod({.035,1.702,0},{.035,1.723,0},.197,.194,trim,18);
    bind(head);
    for(int i=0;i<2;++i){
        double side=i?1:-1,z=.101*side;
        Bone thigh=i?thighR:thighL,shin=i?shinR:shinL,foot=i?footR:footL;
        b.rod({0,.54,z},{0,.985,z},.081,.103,pants,12);
        b.box({.018,.77,z*1.85},{.123,.13,.045},0x586c6c);
        bind(thigh,shin,.54);
        b.rock({0,.54,z},{.088,.086,.084},pants,6,10,0);
        b.rod({0,.17,z},{0,.54,z},.062,.08,pants,12);
        b.rod({0,.102,z},{0,.236,z},.081,.082,boot,12);
        bind(shin,thigh,.54);
        b.box({.048,.022,z},{.277,.044,.146},0x1f2731);
        b.rock({.045,.078,z},{.14,.063,.083},boot,6,10,0);
        b.box({.073,.117,z},{.064,.019,.116},0x966641);
        bind(foot);
        z=.221*side;
        Bone arm=i?armR:armL,elbow=i?elbowR:elbowL,hand=i?handR:handL;
        b.rock({0,1.44,z},{.084,.085,.077},coat,6,10,0);
        b.rod({0,1.13,z},{0,1.44,z},.066,.081,coat,10);
        b.rod({0,1.303,z},{0,1.345,z},.078,.082,trim,10);
        bind(arm,elbow,1.13);
        b.rock({0,1.13,z},{.066,.066,.066},coat,6,10,0);
        b.rod({0,.892,z},{0,1.13,z},.052,.068,coat,10);
        b.rod({0,.871,z},{0,.918,z},.056,.056,boot,10);
        bind(elbow,arm,1.13);
        b.rock({.009,.82,z},{.052,.087,.044},boot,6,9,0);bind(hand);
    }
    result.rest=std::move(b.g);
    return result;
}
Geometry CharacterMesh::deform(const animation::Walker& walker) const{
    auto& rig=animation::Walker::rig();
    auto bones=rig.palette(walker.pose());
    auto result=rest;
    for(size_t i=0;i<result.vertices.size();++i){
        auto& v=result.vertices[i];auto p=v.position,n=v.normal;
        auto d=animation::Rig::skin(bones,{p[0],p[1],p[2]},{n[0],n[1],n[2]},weights.at(i));
        p[0]=float(d.position.x);p[1]=float(d.position.y);p[2]=float(d.position.z);
        n[0]=float(d.normal.x);n[1]=float(d.normal.y);n[2]=float(d.normal.z);
    }
    return result;
}
Geometry capsule_geometry(const animation::Capsule& capsule){
    Builder b{{},{1}};
    auto at=[&](int i,int j){
        double phi=(j<=4?j-4:j-5)*pi/8,theta=i*pi/6;
        auto center=j<=4?capsule.lower:capsule.upper;
        return center+Vec3{cos(theta)*cos(phi),sin(phi),sin(theta)*cos(phi)}*capsule.radius;
    };
    for(int i=0;i<12;++i) for(int j=0;j<9;++j)
        b.quad(at(i,j),at(i+1,j),at(i+1,j+1),at(i,j+1),0xffffff,up);
    return std::move(b.g);
}
Geometry preview_geometry(bool sphere){
    Builder b{{},{486}};
    if(sphere){
        b.rock({0,1.04,0},{1,1,1},0xffffff,52,88,0);
        for(auto& v:b.g.vertices){
            v.normal[0]=v.position[0];v.normal[1]=v.position[1]-1.04f;v.normal[2]=v.position[2];
            for(auto& channel:v.tint) channel=1;
        }
    }else{
        b.box({0,-.09,0},{600,.12,600},0x576271);
        for(int x=-6;x<=6;++x) for(int z=-6;z<=6;++z){
            b.box({x*.52,-.025,z*.52},{.512,.05,.512},(x+z)%2?0x777f89:0x69737f);
        }
        b.rod({0,.0,0},{0,.04,0},.76,.76,0x28374a,64);
        for(int i=0;i<2;++i){
            auto v=i?Vec3{0,0,1}:Vec3{1,0,0};
            auto c=i?0x438bff:0xf15136;
            b.rod(v*.85+up*.02,v*1.66+up*.02,.023,.023,c);
            b.rod(v*1.66+up*.02,v*1.88+up*.02,.079,0.,c);
        }
    }
    return std::move(b.g);
}
Geometry lab_geometry(const physics::LabState& state){
    Builder b{{},{381}};
    constexpr auto frame=0x314453,steel=0x728897,ivory=0xd8e3e2,amber=0xff9a30,cyan=0x13b3bf;
    b.box({0,-.32,0},{35,.6,24},0x526772);
    for(int i=-12;i<=12;++i) for(int j=-8;j<=8;++j)
        b.box({i*1.38,-.052,j*1.38},{1.366,.104,1.366},(i+j)%2?0x9baeb4:0x97a9af);
    b.box({0,4.,-7.75},{48,14,.4},0x1c3143);
    for(int i=-11;i<=11;++i){
        b.box({i*2.,3.9,-7.4},{1.98,8,.45},0x394f61);
        b.box({i*2.,3.,-7.15},{1.93,4.1,.1},0x527187);
        b.box({i*2.,1,-7.03},{1.97,.05,.12},Color(cyan,.6));
        if(i%2==0) b.box({i*2.,5.7,-7.02},{1.65,.11,.12},Color(0xafffff,.6));
    }
    for(int sign:{-1,1}){
        b.box({sign*8.3,2.6,-3.2},{.44,5.2,.50},frame);
        b.box({sign*8.3,2.8,-2.94},{.13,4.5,.07},Color(0x7be7fb,.6));
    }
    for(int i=-1;i<=1;++i){
        const auto x=5.12*i;
        b.box({x,.23,-1.35},{4.92,.46,3.96},frame);
        b.box({x,.5,-1.35},{4.97,.14,4.01},ivory);
        b.box({x,.27,.65},{4.54,.07,.06},Color(i?cyan:amber,.6));
        for(int j=0;j<i+2;++j) b.box({x-1.8+j*.22,.59,.45},{.14,.05,.21},i?cyan:amber);
    }
    // Pendulum and 10 m free fall. Coordinates here are display transforms only.
    b.box({-5.1,4.35,-1.36},{4.42,.18,.3},frame);
    for(double x:{-7.15,-3.05}) b.box({x,2.4,-1.36},{.15,3.7,.19},steel);
    for(int i=0;i<=20;++i)
        b.box({-6.99,1+i*.145,-1.25},{i%2?.16:.29,.03,.04},i%2?ivory:amber);
    Vec3 anchor{-4.73,4.2,-1.36};
    auto tip=anchor+state.pendulum.position*2.78;
    b.rod(anchor,tip,.034,.034,frame);
    b.rock(tip,{.35,.35,.35},cyan,10,16,0);
    if(state.drop.position.y>=0)
        b.rock({-6.48,1+.29*state.drop.position.y,-1.32},{.218,.218,.218},amber,8,12,0);
    // A scaled view of the exact rigid-body fixture.
    auto rigid=[&](Vec3 p){return (p-state.rigid.bridge.deck.position)*.273+Vec3{0,2.94,-1.32};};
    auto& s=state.rigid;
    for(int k:{-1,1}){
        b.box({k*1.7,1.74,-1.32},{.38,2.34,1.4},steel);
        b.box({k*1.7,2.76,-1.32},{.69,.22,1.59},frame);
        b.box({k*1.7,.71,-1.32},{.76,.29,1.65},frame);
        b.box({k*1.7,1.74,-.608},{.08,1.7,.04},Color(s.broken?0xff3826:cyan,.6));
    }
    for(int j=0;j<40;++j){
        bool detached=s.broken && j>=14 && j<26;
        Vec3 point=detached?s.boards[j-14].p:s.bridge.deck.position+Vec3{(j-19.5)*.4,0,0};
        b.box(rigid(point),{.102,.127,1.10},j>=14 && j<26?amber:0xd67f34,detached?s.boards[j-14].angle:0);
    }
    auto r=s.radius*.273;
    b.rock(rigid(s.rock.p),{r,r,r},0xe6532f,10,16,.009);
    // Cloth uses the live constrained vertices, including the pinned top row.
    for(double x:{3.30,6.94}) b.box({x,2.46,-1.32},{.13,3.77,.14},steel);
    b.box({5.12,4.35,-1.32},{3.9,.18,.21},frame);
    using Cloth=physics::Cloth;
    auto node=[&](unsigned i){return Vec3{3.46,4.22,-1.32}+state.cloth.points[i].position*2.6;};
    for(unsigned i=0;i<Cloth::cols;++i) b.box(node(i),{.094,.14,.10},amber);
    for(unsigned i=Cloth::cols;i<state.cloth.points.size();++i) if(i%Cloth::cols){
        unsigned j=i-Cloth::cols;
        b.quad(node(j-1),node(j),node(i),node(i-1),(i%2)?0x108bad:0x32c4d1,{0,0,1});
    }
    // Section view of the wave tank. Color is constant; surface height comes from the solver.
    b.box({0,.16,2.64},{10.57,.32,2.44},frame);
    for(double k:{-1.,1.}) b.box({k*5.18,.94,2.64},{.23,1.71,2.42},steel);
    b.box({0,.3,3.86},{10.54,.085,.05},amber);
    double dx=10.12/state.pool.cells.size();
    for(unsigned i=0;i<state.pool.cells.size();++i){
        auto x=-5.06+(i+.5)*dx;
        auto z=state.pool.cells[i].h;
        b.box({x,.32+.5*z,2.64},{dx,z,2.14},i%2?0x0987b3:0x087da4);
        b.box({x,.337+z,2.64},{dx,.036,2.145},0x41c3c2);
    }
    return std::move(b.g);
}
#include "Flood.inl"
#include "Isotopes.inl"
rhi::Image grain(unsigned seed){
    Random rng{seed};
    rhi::Image a{128,128,{}};
    for(int i=0;i<128*128;++i){
        auto k=std::uint8_t(rng(232,256));
        a.rgba.insert(a.rgba.end(),{k,k,k,255});
    }
    return a;
}
} // namespace ge::render
