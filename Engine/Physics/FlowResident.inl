// The field is resident for one complete physical tick. Geometry, remaps
// and public queries see a coherent snapshot at each tick boundary.
bool FlowBox::residentStep(Report& result,Peer* peer,Skin skin,double rho,double dt,V about,
                           int iterations,const Face& ambient,double relaxation){
    auto& owner=peer?peer->outer:*this;
    WindBatch batch;
    auto grid=[](FlowBox& b,const std::vector<float>& diag){
        return WindBatch::Grid{b.dim,b.p,b.rhs,{b.u[0],b.u[1],b.u[2]},b.closed,diag};
    };
    if(peer){
        auto& patch=peer->patch;
        patch.prepareProjection(true);
        batch.low=patch.area.low;
        batch.joins=patch.pressureLinks;
        batch.inner=grid(*this,patch.subDiag);
        batch.outer=grid(owner,patch.diag);
    }else batch.outer=grid(*this,inv);
    batch.sweeps=iterations;
    batch.edge=float(relaxation*dx);batch.ambient=ambient;

    // The pressure samples follow the wall order. Velocity samples are
    // unique even where two adjacent walls react on the same open face.
    auto& slot=scratch.slot;
    if(skin.mu>0.)slot.resize(3*p.size());
    batch.wall.swap(scratch.wall);batch.mac.swap(scratch.mac);
    batch.wall.clear();batch.mac.clear();
    batch.wall.reserve(faces.size());
    batch.mac.reserve(faces.size()*2);
    for(const auto& w:faces){
        batch.wall.push_back(w.fluid);
        if(skin.mu<=0.)continue;
        for(int j=0;j<2;++j){
            const int a=(w.axis+j+1)%3;
            for(int q:{w.fluid,w.fluid+stride[a]})if(!(closed[q]&(1<<a))){
                const auto key=std::uint32_t(a*p.size()+q);
                if(slot[key]<batch.mac.size()&&batch.mac[slot[key]]==key)continue;
                slot[key]=std::uint32_t(batch.mac.size());
                batch.mac.push_back(key);
            }
        }
    }
    // Scratch loads and reports stay private until the final fence.
    // Rejected or interrupted batches can be replayed from exactly the
    // original velocities, pressure history and time scale on the host.
    auto shearOut=skin.faceForce;
    auto& shear=scratch.shear;auto& sum=scratch.sum;auto& normal=scratch.normal;
    shear.resize(shearOut.size());sum.assign(shearOut.size(),{});normal.assign(skin.facePressure.size(),{});
    skin.faceForce=shear;
    Report out=result,visc{};
    double left=dt,span=0.,rate=0.,previous=lastDt,coarsePrevious=owner.lastDt;
    // The list of open degrees of freedom cannot change inside one batch.
    // Resolve slots once. Repeated slots on neighbouring walls are deliberate.
    auto& contact=scratch.contacts;
    auto& speed=scratch.velocity;
    const bool split=skin.mu>0. && faces.size()>=512;
    constexpr unsigned none=~0u;
    if(split){
        contact.resize(faces.size());speed.resize(batch.mac.size());
        for(size_t i=0;i<faces.size();++i){
            const auto& w=faces[i];
            for(int j=0;j<2;++j){
                const int a=(w.axis+j+1)%3;
                auto& pair=contact[i].pair[j];
                pair.index[0]=pair.index[1]=none;
                unsigned used=0;
                for(int q:{w.fluid,w.fluid+stride[a]})if(!(closed[q]&(1<<a)))
                    pair.index[used++]=slot[a*p.size()+q];
            }
        }
    }
    const double area=dx*dx,y=.5*dx;
    auto tangent=[](V v,int a){return a==0?v.x:a==1?v.y:v.z;};
    auto prepare=[&](WindBatch::Samples s){
        // The backend's readback mapping expires at the next dispatch. The
        // reduction below intentionally uses a private copy, including on failure.
        if(s.velocity.size()!=speed.size()||s.tendency.size()!=speed.size())
            throw std::invalid_argument("wall sample count");
        std::copy(s.velocity.begin(),s.velocity.end(),speed.begin());
        auto evaluate=[&](int lo,int hi)noexcept{
            for(int i=lo;i<hi;++i){
                auto& c=contact[i];
                const V moving=skin.velocity.empty()?V{}:skin.velocity[i];
                for(int j=0;j<2;++j){
                    auto& t=c.pair[j];
                    if(t.index[0]==none){t.slip=0.;continue;}
                    double mean=speed[t.index[0]];
                    if(t.index[1]!=none)mean=(mean+double(speed[t.index[1]]))*.5;
                    t.slip=mean-tangent(moving,(faces[i].axis+j+1)%3);
                }
                const double a=c.pair[0].slip,b=c.pair[1].slip;
                c.speed=std::sqrt(a*a+b*b);
                if(c.speed==0.){c.factor=0.;continue;}
                // The public traction path checks the same domain. Propagate
                // invalid samples on the caller, never from a worker thread.
                const double re=c.speed*y*rho/skin.mu;
                c.factor=c.speed<=1.e4&&re<std::exp2(44.)?skin.mu/y*shearFactor(re):-1.;
            }
        };
        slices(int(faces.size()),vectorized()&&faces.size()>=1800,evaluate);
        double peak=0.;
        // Both the order of additions and the float cast are observable by
        // the next transport step. Keep scatter serial, even at shared edges.
        for(const auto& c:contact){
            if(c.factor<0.)throw std::invalid_argument("wind shear inputs");
            if(c.speed==0.)continue;
            peak=std::max(peak,c.factor/(rho*dx));
            for(const auto& t:c.pair)if(t.index[0]!=none){
                const int count=t.index[1]==none?1:2;
                const double reaction=-(c.factor*area*t.slip)/count;
                const float change=float(reaction/(rho*area));
                s.tendency[t.index[0]]+=change;
                if(count==2)s.tendency[t.index[1]]+=change;
            }
        }
        return 8.*peak;
    };
    // Only impulse scatter and the step length gate GPU integration. The
    // ordered moment/power reduction can overlap the resulting device work.
    auto account=[&]()noexcept{
        const double weight=span/dt;
        for(size_t i=0;i<faces.size();++i){
            const auto& c=contact[i];const auto& w=faces[i];
            const V moving=skin.velocity.empty()?V{}:skin.velocity[i];
            const int a0=(w.axis+1)%3,a1=(w.axis+2)%3;
            if(tangent(moving,a0)||tangent(moving,a1))++visc.movingFaces;
            if(c.speed==0.)continue;
            const double tau=c.factor*c.speed;
            visc.frictionPeakPa=std::max(visc.frictionPeakPa,tau);
            visc.maxYplus=std::max(visc.maxYplus,y*std::sqrt(tau*rho)/skin.mu);
            const V arm=w.arm+direction[w.axis]*double(w.sign)*y-about;
            V loadSum{};
            for(int j=0;j<2;++j){
                const auto& t=c.pair[j];
                if(t.index[0]==none)continue;
                const int a=j?a1:a0;
                const double f=c.factor*area*t.slip;
                const V load=direction[a]*f;
                loadSum=loadSum+load;
                visc.shear=visc.shear+load;
                visc.shearMoment=visc.shearMoment+math::cross(arm,load);
                visc.dissipatedW+=f*t.slip;
                visc.surfaceW+=f*tangent(moving,a);
                const int count=t.index[1]==none?1:2;
                const double reaction=-f/count;
                const V force=direction[a]*reaction;
                const V moment=math::cross(arm,force);
                for(int k=0;k<count;++k){
                    visc.fluidW+=reaction*speed[t.index[k]];
                    visc.fluidShear=visc.fluidShear+force;
                    visc.fluidShearMoment=visc.fluidShearMoment+moment;
                }
            }
            if(!sum.empty())sum[i]=sum[i]+loadSum*weight;
        }
    };
    std::optional<PressureSolver::Reduction> pending;
    auto finish=[&](){
        if(pending)pending->finish();
        batch.account=nullptr;
    };
    auto integrate=[&](std::span<const float> values){
        Report stage{};
        stage.faces=int(faces.size());stage.solids=obstacles;
        pressureLoads(stage,about,normal,span/dt,rho*dx/span,values);
        blend(out,stage,visc,span/dt,iterations,span*rate);
    };
    batch.next=[&](WindBatch::Samples s){
        finish();
        if(span>0.)integrate(s.previousPressure);
        if(out.substeps>=64)throw std::runtime_error("flow substep budget");
        visc={};
        rate=double(s.outerLimit)/owner.dx;
        if(peer)rate=std::max(rate,double(s.innerLimit)/dx);
        if(split)rate+=prepare(s);
        else if(skin.mu>0.){
            const SampleMap samples{slot,s.velocity,s.tendency};
            rate+=traction(skin,rho,about,visc,&samples);
        }
        span=left/std::max(1.,std::ceil(left*rate/.94));
        if(split)batch.account=&pending.emplace(account);
        else if(skin.mu>0.)for(size_t i=0;i<sum.size();++i)
            sum[i]=sum[i]+shear[i]*(span/dt);
        left-=span;
        auto ratio=[&](double old){return old>0.&&old!=span?float(span/old):1.f;};
        WindBatch::Step step{float(span/owner.dx),float(span/dx),ratio(coarsePrevious),ratio(previous),left<=dt*1.e-10};
        previous=coarsePrevious=span;
        return step;
    };
    const bool done=owner.solver->advanceWind(batch);
    batch.wall.swap(scratch.wall);batch.mac.swap(scratch.mac);
    if(!done)return false;
    finish();
    integrate({});
    pa=rho*dx/span;lastDt=span;
    owner.lastDt=span;owner.pa=rho*owner.dx/span;
    out.peak=std::sqrt(double(batch.peakSquared));
    // The readback fence has completed. Each norm retains the exact
    // reference ordering and reads only the committed grids.
    independent(peer?4:2,vectorized()&&p.size()>=65536,[&](int job)noexcept{
        if(job==0){
            double before=0.;
            for(const auto& set:parity)for(int q:set)before+=double(rhs[q])*rhs[q];
            out.before=std::sqrt(before/double(parity[0].size()+parity[1].size()))/dx;
        }else if(job==1)out.after=divergenceRms();
        else{
            auto& patch=peer->patch;
            double norm=0.;
            for(int q:patch.exterior){
                const double value=job==2?owner.rhs[q]:FlowPatch::divergence(owner,q);
                norm+=value*value;
            }
            (job==2?patch.audit.exteriorBefore:patch.audit.exteriorAfter)=std::sqrt(norm/patch.exterior.size())/owner.dx;
        }
    });
    if(peer){
        auto& patch=peer->patch;
        auto& audit=patch.audit;
        double jump=0.;
        for(const auto& l:patch.seam)for(int t:l.inner)
            jump=std::max(jump,std::abs(double(2.f*owner.p[l.outer]-p[t]))*pa);
        audit.pressureStep=jump;audit.sweeps=iterations;audit.mismatch=patch.fluxError(owner);
    }
    if(!std::isfinite(out.after+out.before+out.peak+math::length(out.force)))
        throw std::runtime_error("unstable flow state");
    std::copy(sum.begin(),sum.end(),shearOut.begin());
    std::copy(normal.begin(),normal.end(),skin.facePressure.begin());
    result=out;
    return true;
}
