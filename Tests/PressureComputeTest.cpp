#include "Physics/FlowPatch.hpp"
#include "Physics/WindBatch.hpp"
#include "RHI/PressureCompute.hpp"
#include <Windows.h>
#include <d3d12.h>
#include <d3d12sdklayers.h>
#include <wrl/client.h>
#include <chrono>
#include <cmath>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string_view>
using namespace ge::physics;
using namespace ge::math;
using Backend=std::shared_ptr<PressureSolver>;
namespace {
using Mask=std::vector<unsigned char>;
void require(bool ok,const char* s){if(!ok)throw std::runtime_error(s);}
Mask shape(const FlowBox& g,double x=0.){
    Mask mask;
    for(int k=0;k<g.count(2);++k)for(int j=0;j<g.count(1);++j)for(int i=0;i<g.count(0);++i){
        auto p=g.point(i,j,k)-Vec3{x,.73,0.};
        mask.push_back(dot(p,p)<.23);
    }
    return mask;
}
std::uint64_t checked=0;
void compare(const FlowBox& a,const FlowBox& b){
    double dp=0.,du=0.;int np=0,nu=0;
    for(int k=0;k<a.count(2);++k)for(int j=0;j<a.count(1);++j)for(int i=0;i<a.count(0);++i){
        auto q=a.point(i,j,k);
        auto p=std::abs(a.pressure(q)-b.pressure(q));auto v=a.velocity(q)-b.velocity(q);
        require(std::isfinite(p)&&std::isfinite(dot(v,v)),"nonfinite");
        dp=std::max(p,dp);du=std::max(length(v),du);
        np+=p>0;nu+=dot(v,v)>0;++checked;
    }
    if(np||nu)std::cout<<"grid "<<a.count(0)<<" pressure differences "<<np<<" Pa "<<dp<<" velocity "<<nu<<" m/s "<<du<<std::endl;
    require(dp==0.&&du==0.,"pressure/velocity mismatch");
}
// An independent partial scalar stencil checks reuse even for other callers
// sharing one queue, sparse edits on block boundaries and dense invalidation.
void residency(const Backend& device){
    constexpr int x=24,y=11,z=17,sy=x+2,sz=sy*(y+2),n=sz*(z+2);
    std::vector<float> p(n),rhs(n),diag(n),saved,other(n);
    for(int k=1;k<=z;++k)for(int j=1;j<=y;++j)for(int i=1;i<=x;++i){
        auto q=k*sz+j*sy+i;
        diag[q]=1.f/6.f;rhs[q]=float(q%29-15)*.03125f;
    }
    auto run=[&](float scale,bool transient){
        auto want=p;
        for(int pass=0;pass<10;++pass)for(int k=1;k<=z;++k)for(int j=1;j<=y;++j)for(int i=1;i<=x;++i){
            int q=k*sz+j*sy+i;
            if(!diag[q]||((k+j+i+pass)&1)==0)continue;
            float sum=(want[q-1]+want[q+1])+(want[q-sy]+want[q+sy])+(want[q-sz]+want[q+sz]);
            want[q]+=1.72f*((sum-rhs[q])*diag[q]-want[q]);
        }
        PressureSolver::Level a{{x,y,z},p,rhs,diag,scale};
        require(device->solve({a,{},{},5,transient}),"direct dispatch");
        require(!memcmp(want.data(),p.data(),p.size()*sizeof(float)),"resident pressure mismatch");
    };
    auto cold=device->status();
    run(1.f,false);
    auto before=device->status();
    require(before.seedBytes-cold.seedBytes==4*n,"cold upload");
    run(1.f,false);
    saved=p;
    for(auto& q:p)q*=.75f;
    p[255]=-.5f;p[256]=.25f;p[n-1]=-0.f;diag[512]=.2f;
    run(.75f,false);
    auto partial=device->status();
    require(partial.seedBytes==before.seedBytes+24&&partial.diagBytes==before.diagBytes+8&&
            partial.rescaled==before.rescaled+1,"sparse seed/diagonal bytes");
    saved=p;
    p.assign(n,0.f);rhs.assign(n,0.f);rhs[512]=.3f;
    run(1.f,true);
    auto temp=device->status();
    require(temp.uploads==partial.uploads+8&&temp.temporary==partial.temporary+1,"constraint scratch");
    p=saved;run(1.f,false);
    require(device->status().seedBytes==partial.seedBytes,"history lost");
    other=p;p.assign(n,.125f);rhs.assign(n,.25f);diag.assign(n,.16f);
    run(.8f,false);p=other;run(1.f,false);
    auto dense=device->status();
    require(dense.seedBytes==partial.seedBytes+8*n&&dense.diagBytes==partial.diagBytes+4*n,"dense fallback");
    p.assign(n,.5f);run(1.f,true); // nonzero transient, dense RHS
    auto status=device->status();
    require(status.seedBytes+status.diagBytes+status.rhsBytes+status.linkBytes==status.uploads,"transfer accounting");
    require(status.warm>=3&&status.scatters>=2&&status.preparations>=2,"missing cache work");
    PressureSolver::Level malformed{{x,y,z},p,rhs,std::span(diag).first(n-1)};
    saved=p;
    require(!device->solve({malformed,{},{},5})&&p==saved&&!device->status().ready,"failure isolation");
    std::cout<<"PASS resident and rescaled pressure, sparse/dense edits, independent temporary/history, invalid call isolation\n";
}
// Reject after two complete wall callbacks. Only caller-owned scratch
// may have changed before the final commit.
struct RejectBatch final:PressureSolver {
    int callbacks{},accounted{};
    bool windEnabled()const noexcept override{return true;}
    bool advanceWind(WindBatch& b)noexcept override{
        std::vector<float> wall(b.wall.size(),.5f),speed(b.mac.size(),12.f),d(speed.size(),.25f);
        for(int i=0;i<2;i++){
            b.next({60.f,60.f,wall,speed,d});
            // Test both a completed accounting callback and a pending one
            // when the batch aborts. Completion must be idempotent.
            if(!i&&b.account){b.account->finish();b.account->finish();++accounted;}
            ++callbacks;
        }
        return false;
    }
    bool solve(const Call&)noexcept override{return false;}
    Status status()const override{return {};}
};
void equalReport(const FlowBox::Report& a,const FlowBox::Report& b){
#define FIELD(f) require(a.f==b.f,"transport mismatch " #f)
    FIELD(force);FIELD(moment);FIELD(pressureForce);FIELD(pressureMoment);FIELD(shear);FIELD(shearMoment);
    FIELD(fluidShear);FIELD(fluidShearMoment);FIELD(dissipatedW);FIELD(surfaceW);FIELD(fluidW);
    FIELD(maxYplus);FIELD(frictionPeakPa);FIELD(movingFaces);FIELD(normalFaces);FIELD(normalPeak);
    FIELD(pressureW);FIELD(before);FIELD(after);FIELD(peak);FIELD(minPa);FIELD(maxPa);FIELD(solids);
    FIELD(faces);FIELD(iterations);FIELD(substeps);FIELD(maxCourant);
#undef FIELD
}
void movingContacts(const Backend& solver){
    FlowBox host(48,24,48,.16);
    Mask mask;
    for(int k=0;k<48;k++)for(int j=0;j<24;j++)for(int i=0;i<48;i++)
        mask.push_back(i>0&&j>0&&k>0&&i%3==0&&j%3==0&&k%3==0);
    host.mask(mask);
    const Vec3 wind{15.1,-.3,4.2};
    host.reset(wind);host.condition(30);
    auto device=host;device.setPressureSolver(solver);
    const size_t n=host.wallCount();
    require(n>=1800,"insufficient moving faces");
    std::vector<Vec3> motion(n),pu(n),pv(n),su(n),sv(n);
    for(int tick=0;tick<3;++tick){
        for(size_t i=0;i<n;i++)motion[i]={.011*double(i%19),-.024*tick,1.32};
        auto run=[&](FlowBox& box,std::vector<Vec3>& p,std::vector<Vec3>& s){
            FlowBox::Skin skin{1.81e-5,motion,s};skin.facePressure=p;
            return box.advance(wind,1.185,.013,{.11,.62,.07},31,skin);
        };
        auto a=run(host,pu,su),b=run(device,pv,sv);
        equalReport(a,b);compare(host,device);
        require(a.substeps>1&&pu==pv&&su==sv,"overlapped wall loads or single step");
    }
}
void longTransport(const Backend& solver,bool nested){
    FlowBox host(32,17,30,.16);
    const Vec3 wind{16.25,-.5,-7.1};
    if(!nested)host.mask(shape(host));
    host.reset(wind);auto device=host;device.setPressureSolver(solver);
    std::unique_ptr<FlowPatch> a,b;
    if(nested){
        auto region=FlowPatch::Region{{8,0,7},{16,11,16}};
        a=std::make_unique<FlowPatch>(host,region);b=std::make_unique<FlowPatch>(device,region);
        auto mask=shape(a->child());a->seed(host,mask);b->seed(device,mask);
        a->condition(host,{},105);b->condition(device,{},105);
    }else{host.condition(89);device.condition(89);}
    int count=0;
    for(int tick=0;tick<20;tick++){
        if(tick==9||tick==16){
            auto m=shape(nested?a->child():host,tick==9?.15:-.07);
            auto r=nested?a->remap(host,m,47,{}):host.remap(m,47);
            auto s=nested?b->remap(device,m,47,{}):device.remap(m,47);
            require(r.before==s.before&&r.after==s.after&&r.exposed,"remap pressure history");
        }
        auto& grid=nested?a->child():host;
        for(int i=0;i<grid.wallCount();++i){
            const auto [p,n]=grid.wall(i);
            require(grid.wallOwner(i)==grid.number(p+n*(.5*grid.spacing())),"wall mask owner changed");
        }
        std::vector<Vec3> motion(grid.wallCount()),pu(motion),pv(motion),su(motion),sv(motion);
        for(size_t i=0;i<motion.size();i++)motion[i]={.01*double(i%17),-.017*tick,1.4};
        auto run=[&](FlowBox& box,FlowPatch* patch,auto& p,auto& s){
            FlowBox::Skin skin{1.81e-5,motion,s};
            skin.facePressure=p;
            skin.boundary.linear={.1,.007*tick,-.05};skin.boundary.angular={.03,.001*tick,.09};
            skin.boundary.extendVelocity=true;
            const Vec3 next{wind.x-.13*tick,.02*tick,wind.z+.1*tick},pivot{.11,.62,.07};
            const double dt=.0105+.0015*(tick%3);
            return patch?patch->advance(box,next,1.185,dt,pivot,31,skin):box.advance(next,1.185,dt,pivot,31,skin);
        };
        auto x=run(host,a.get(),pu,su),y=run(device,b.get(),pv,sv);
        compare(host,device);
        if(nested){
            compare(a->child(),b->child());
            require(a->audit.exteriorAfter==b->audit.exteriorAfter&&a->audit.exteriorBefore==b->audit.exteriorBefore&&
                    a->audit.pressureStep==b->audit.pressureStep&&a->audit.mismatch==b->audit.mismatch,"seam diagnostics");
        }
        equalReport(x,y);
        require(pu==pv&&su==sv&&x.maxCourant<=.940001,"per-wall loads or CFL");
        count+=x.substeps;
    }
    require(count>40,"missing adaptive substeps");
    std::cout<<"PASS transport ticks=20 nested="<<nested<<" substeps="<<count<<" exact wall forces, power and peaks\n";
}
void single(const Backend& b,int n){
    FlowBox host(n,15,22,.2);host.mask(shape(host));host.reset({6.,0.,-2.});
    auto device=host;device.setPressureSolver(b);
    host.condition(39);device.condition(39);compare(host,device);
    for(int count:{1,5,6,7,32,61}){
        auto u=host.advance({6.,0.,-2.},1.21,.009,{},count);
        auto v=device.advance({6.,0.,-2.},1.21,.009,{},count);
        compare(host,device);
        require(u.force==v.force&&u.moment==v.moment,"force mismatch");
    }
}
void coupled(const Backend& backend){
    FlowBox host(32,16,34,.2);
    Vec3 wind{4.3,0.,-1.6};
    host.reset(wind);auto gpu=host;gpu.setPressureSolver(backend);
    for(auto region:{FlowPatch::Region{{8,0,8},{16,10,18}},FlowPatch::Region{{6,0,9},{16,10,18}},FlowPatch::Region{{5,0,5},{20,11,23}}}){
        FlowPatch a(host,region),b(gpu,region);
        auto mask=shape(a.child());
        a.seed(host,mask);b.seed(gpu,mask);
        FlowBox::Skin skin{};skin.mu=1.81e-5;skin.boundary.linear={.05,.03,0.};
        skin.boundary.extendVelocity=true;
        a.condition(host,skin.boundary,157);b.condition(gpu,skin.boundary,157);
        compare(a.child(),b.child());compare(host,gpu);
        for(int n:{1,6,7,23,24,48}){
            if(n==23){
                auto changed=shape(a.child(),.13);
                auto r=a.remap(host,changed,49,{}),s=b.remap(gpu,changed,49,{});
                require(r.exposed&&r.after==s.after,"relabel");
            }
            auto advance=[&](auto& f,auto& c){return f.advance(c,wind,1.2,n%2?.009:.012,{},n,skin);};
            auto r=advance(a,host);auto s=advance(b,gpu);
            compare(a.child(),b.child());compare(host,gpu);
            require(r.force==s.force&&r.moment==s.moment&&r.pressureW==s.pressureW,"patch load");
            require(a.audit.mismatch==b.audit.mismatch&&a.audit.pressureStep==b.audit.pressureStep&&!b.child().wallLeak(),"seam");
        }
    }
}
}
int main(int argc,char** argv)try{
    if(argc>1&&std::string_view(argv[1])=="--debug"){
        Microsoft::WRL::ComPtr<ID3D12Debug> debug;
        require(SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug))),"debug interface");
        debug->EnableDebugLayer();
    }
    auto off=ge::rhi::createPressureCompute(false);
    single(off,17);coupled(off);
    require(off->status().failed>0&&!off->status().completed,"CPU fallback");
    auto solver=ge::rhi::createPressureCompute();
    auto init=solver->status();
    if(!init.ready){std::cout<<"unavailable "<<init.reason<<std::endl;return 77;}
    FlowBox reference(12,10,12,.1,FlowBox::Execution::serial);
    reference.setPressureSolver(solver);require(!reference.pressureSolver(),"serial bypass");
    auto start=checked;
    std::cout<<"device "<<init.adapter<<std::endl;
    single(solver,19);single(solver,32);coupled(solver);
    auto info=solver->status();
    std::cout<<"checked="<<checked-start<<" calls="<<info.completed<<" dispatch="<<info.dispatches
             <<" tables="<<info.layoutChanges<<" coefficients="<<info.coefficientUploads
             <<" upload="<<info.uploads<<" download="<<info.downloads<<" ms="<<info.elapsedMs
             <<" fail="<<info.failed<<" "<<info.reason<<std::endl;
    require(info.reductions==info.completed&&info.reductionMs>0.,"missing pending reductions");
    std::cout<<"PASS host residual after submission "<<info.reductions<<" projections\n";
    require(info.ready&&info.completed>=38&&info.failed==0&&info.coefficientUploads<info.completed&&info.layoutChanges>=5,"unverified backend");
    require(info.uploads<info.downloads*2&&info.temporary==3&&info.rescaled>0&&info.warm>=30,"transfer reuse");
    require(info.seedBytes+info.rhsBytes+info.diagBytes+info.linkBytes==info.uploads,"transfer totals");
    residency(ge::rhi::createPressureCompute());
    auto transport=ge::rhi::createPressureCompute(true,true);
    require(transport->windEnabled(),"no hardware transport");
    auto prior=checked;
    single(transport,19);single(transport,32);coupled(transport);
    auto w=transport->status();
    std::cout<<"resident checked="<<checked-prior<<" steps="<<w.windSteps<<" batches="<<w.batches<<" sync="<<w.windSyncs
             <<" bytes="<<w.windUpload<<" read="<<w.windDownload<<" failed="<<w.windFailed<<' '<<w.reason<<std::endl;
    require(w.batches==30&&w.windSteps>=30&&w.windSyncs==w.batches+w.windSteps&&!w.windFailed,"resident counts");

    auto rejected=std::make_shared<RejectBatch>();
    for(bool patch:{false,true}){longTransport(transport,patch);longTransport(rejected,patch);}
    require(rejected->callbacks==80,"interrupted wind callbacks");
    auto end=transport->status();
    require(end.batches==70&&end.windReady&&!end.windFailed&&end.windFieldRead+end.windSamples==end.windDownload&&
            end.windReactions>0&&end.windSyncs==end.batches+end.windSteps,"incomplete resident steps");
    std::cout<<"PASS rollback after 80 contact callbacks, device steps="<<end.windSteps<<" total batches="<<end.batches<<'\n';
    const auto accounted=rejected->accounted;
    movingContacts(transport);movingContacts(rejected);
    auto more=transport->status();
    require(more.batches-end.batches==3&&!more.windFailed&&more.windSteps>end.windSteps&&
            more.windAccounts-end.windAccounts==more.windSteps-end.windSteps&&rejected->accounted-accounted==3,
            "missed contact accounting");
    std::cout<<"PASS ordered moving walls, overlapped steps="<<more.windAccounts-end.windAccounts<<" + 3 rollback batches\n";
    std::cout<<"PASS CPU fallback, even and odd rows, 2:1 seams, mask motion, relocation, matching pressures, velocities and loads\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
