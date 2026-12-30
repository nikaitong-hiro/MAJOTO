FlowPatch::Region FlowPatch::occupied(const Box& c,std::span<const unsigned char> body){
    const auto [nx,ny,nz]=c.dim;
    if(body.size()!=size_t(nx*ny*nz))throw std::invalid_argument("patch extent");
    // Most rows are empty. Only the endpoints of a non-empty row can
    // enlarge the bounds, even if that row contains multiple segments.
    static constexpr std::array<unsigned char,192> zero{};
    I lo=c.dim,hi{};
    for(int k=0;k<nz;++k)for(int j=0;j<ny;++j){
        const auto row=body.data()+(k*ny+j)*nx;
        if(!std::memcmp(row,zero.data(),nx))continue;
        int a=0,b=nx;
        while(!row[a])++a;
        while(!row[b-1])--b;
        lo[0]=std::min(lo[0],a);hi[0]=std::max(hi[0],b);
        lo[1]=std::min(lo[1],j);hi[1]=std::max(hi[1],j+1);
        lo[2]=std::min(lo[2],k);hi[2]=k+1;
    }
    if(!hi[0])throw std::invalid_argument("empty patch");
    return {lo,{hi[0]-lo[0],hi[1]-lo[1],hi[2]-lo[2]}};
}
FlowPatch::Region FlowPatch::enclose(const Box& c,std::span<const unsigned char> body,int pad){
    if(pad<2||pad>32)throw std::invalid_argument("patch extent");
    auto [lo,hi]=occupied(c,body);
    for(int d=0;d<3;++d)hi[d]+=lo[d];
    Region r{};
    for(int d=0;d<3;++d){
        const int edge=d==1?0:1;
        int start=d==1?0:lo[d]-pad;
        int stop=hi[d]+pad;
        // Quantize to four parent cells for stable layout and x SIMD.
        int size=std::min(c.dim[d]-edge-1,4*((stop-start+3)/4));
        if(size<2)throw std::invalid_argument("coarse domain too small");
        r.size[d]=size;
        r.low[d]=std::clamp(start-(size-(stop-start))/2,edge,c.dim[d]-1-size);
        if((d!=1&&lo[d]-r.low[d]<1)||r.low[d]+size-hi[d]<1)
            throw std::invalid_argument("patch clearance");
    }
    return r;
}
void FlowPatch::check(const Box& c)const{
    if(c.dim!=dimensions||c.dx!=fine.dx*2.||c.centre!=V{}||c.obstacles||c.prescribed)
        throw std::invalid_argument("patch needs an uncovered parent domain");
}
FlowPatch::FlowPatch(const Box& c,Region region):area(region),dimensions(c.dim),
    fine(2*std::clamp(area.size[0],0,97),2*std::clamp(area.size[1],0,97),
         2*std::clamp(area.size[2],0,97),c.dx*.5,c.execution){
    check(c);
    const auto lo=area.low,d=area.size;
    for(int a=0;a<3;++a)if(lo[a]<(a==1?0:1)||lo[a]>=c.dim[a]-d[a]||(a==1&&lo[a]))
        throw std::invalid_argument("invalid patch offset");
    fine.centre={(lo[0]+.5*(d[0]-c.dim[0]))*c.dx,0.,(lo[2]+.5*(d[2]-c.dim[2]))*c.dx};
    diag=c.inv;rhsBase.resize(c.p.size());original.resize(fine.p.size());
    for(int k=0;k<d[2];k++)for(int j=0;j<d[1];j++)for(int i=0;i<d[0];i++){
        const int q=c.cell(i+lo[0],j,k+lo[2]),t=fine.cell(i*2,j*2,k*2);
        unsigned hi=unsigned(i+1==d[0])|(unsigned(j+1==d[1])<<1)|(unsigned(k+1==d[2])<<2);
        covered.push_back({q,t,hi});diag[q]=0.f;
        const int pos[]{i,j,k};
        for(int a=0;a<3;a++)for(int sign:{-1,1}){
            // sign points from the parent into the child.
            if((sign>0&&(pos[a]||a==1))||(sign<0&&pos[a]!=d[a]-1))continue;
            const int outer=q-sign*c.stride[a];
            const int x=t+(sign<0?fine.stride[a]:0);
            const int u=fine.stride[(a+1)%3],v=fine.stride[(a+2)%3];
            seam.push_back({a,sign,outer,q+(sign<0?c.stride[a]:0),{x,x+u,x+v,x+u+v}});
            diag[outer]=1.f/(1.f/diag[outer]+1.f/3.f);
        }
    }
    for(const auto& set:c.parity)for(int q:set)if(diag[q])exterior.push_back(q);
    audit.interfaces=int(seam.size());audit.fineCells=8*area.count();
    audit.active=int(exterior.size())+audit.fineCells;
}
void FlowPatch::clearFaces(std::span<const unsigned char> body)const{
    const auto [x,y,z]=fine.dim;
    if(body.size()!=size_t(x*y*z))throw std::invalid_argument("patch mask size");
    for(int k=0;k<z;++k)for(int j=0;j<y;++j){
        const auto row=body.data()+(k*y+j)*x;
        if(j>=y-2||k<2||k>=z-2){
            if(std::none_of(row,row+x,[](unsigned char c){return c!=0;}))continue;
        }else if(!(row[0]|row[1]|row[x-2]|row[x-1]))continue;
        throw std::invalid_argument("patch needs a fluid collar");
    }
}
void FlowPatch::seed(const Box& c,std::span<const unsigned char> body,const FlowPatch* old){
    check(c);clearFaces(body);
    if(old==this)throw std::invalid_argument("self seed");
    if(old)old->check(c);
    auto& f=fine;
    f.mask(body);subDiag.clear();f.reset(c.lastWind);
    f.pa=.5*c.pa;f.lastDt=c.lastDt;
    const auto [nx,ny,nz]=f.dim;
    for(int k=0;k<nz;++k)for(int j=0;j<ny;++j)for(int i=0;i<nx;++i){
        const int q=c.cell(area.low[0]+i/2,j/2,area.low[2]+k/2),t=f.cell(i,j,k);
        const int pos[]{i,j,k};
        const auto point=f.point(i,j,k);
        const bool same=old&&old->fine.contains(point);
        const int prior=same?old->fine.address(point):0;
        if(f.inv[t])f.p[t]=same&&old->fine.inv[prior]?old->fine.p[prior]:2.f*c.p[q];
        for(int a=0;a<3;++a){
            const auto next=q+c.stride[a];
            if(!(f.closed[t]&(1<<a))){
                const bool keep=same&&!(old->fine.closed[prior]&(1<<a));
                f.u[a][t]=keep?old->fine.u[a][prior]:(pos[a]&1)?.5f*(c.u[a][q]+c.u[a][next]):c.u[a][q];
            }
            if(pos[a]==f.dim[a]-1)f.u[a][t+f.stride[a]]=c.u[a][next];
        }
    }
    // Shared faces are single fluxes. If the new boundary cuts through
    // old fine cells, retain transverse variations around the parent mean.
    for(auto& link:seam){
        const int a=link.axis,off=link.sign<0?f.stride[a]:0;
        double avg=0.;for(int t:link.inner)avg+=.25*f.u[a][t+off];
        const float delta=float(c.u[a][link.normal]-avg);
        for(int t:link.inner)f.u[a][t+off]+=delta;
    }
}
void FlowPatch::halo(const Box& c){
    auto& f=fine;
    // Interpolate the transverse staggered faces on the coarse side.
    for(const auto& link:seam){
        const int a=link.axis;
        for(int h=0;h<4;++h){
            int dst=link.inner[h]-link.sign*f.stride[a];
            for(int m=0;m<2;++m){
                int b=(a+1+m)%3;
                const auto x=c.u[b][link.outer];
                f.u[b][dst]=(h&(1<<m))?.5f*(x+c.u[b][link.outer+c.stride[b]]):x;
            }
        }
    }
}
double FlowPatch::coarseRate(Box& c,const Box::Face& wind,double relaxation){
    auto& f=fine;
    double rate=c.tendencies(wind,relaxation);
    for(const auto& link:seam){
        const int a=link.axis,off=link.sign<0?f.stride[a]:0;
        for(int t:link.inner)f.advected[a][t+off]=.5f*c.advected[a][link.normal];
    }
    return rate;
}
float FlowPatch::divergence(const Box& c,int q){
    return (c.u[0][q+1]-c.u[0][q])+(c.u[1][q+c.stride[1]]-c.u[1][q])+
           (c.u[2][q+c.stride[2]]-c.u[2][q]);
}
void FlowPatch::prepareProjection(bool device){
    auto& f=fine;
    if(subDiag.empty()){
        subDiag=f.inv;
        for(const auto& link:seam)for(int t:link.inner)
            subDiag[t]=1.f/(1.f/subDiag[t]-1.f/3.f);
    }
    if(device&&!pressureLinks){
        auto list=std::make_shared<PressureSolver::Layout>();
        list->reserve(seam.size());
        for(const auto& l:seam)list->push_back({l.outer,l.inner});
        pressureLinks=std::move(list);
    }
}
void FlowPatch::solve(Box& c,double dt,double rho,int sweeps,bool remapping,float fineScale,PressureSolver::Reduction& work){
    FlowTimer timer(bool(c.solver));
    float scale=1.f;
    auto& f=fine;
    if(remapping){
        saved.resize(c.p.size());
        saved.swap(c.p);
        std::fill(c.p.begin(),c.p.end(),0.f);
    }else{
        if(c.lastDt>0.&&dt!=c.lastDt){
            scale=float(dt/c.lastDt);
            for(auto& p:c.p)p*=scale;
        }
        c.lastDt=dt;c.pa=rho*c.dx/dt;
    }
    slices(int(exterior.size()),c.vectorized()&&exterior.size()>=65536,[&](int lo,int stop){
        for(int i=lo;i<stop;i++){
            const int q=exterior[i];
            c.rhs[q]=remapping?0.f:divergence(c,q);
        }
    });
    for(const auto& cell:covered)c.p[cell.c]=0.f;
    // Cell-centre separation across a 2:1 seam is 3/4 parent pitch.
    // Potential units are dt/(rho*local pitch). At a join the correction
    // from coarse into fine is 4/3 Pc - 2/3 Pf. The four child fluxes
    // contribute their area mean to the single coarse divergence equation.
    prepareProjection(bool(c.solver));
    if(c.solver){
        timer.lap(c.cost.assemble);
        const bool done=c.solver->solve({c.level(diag,scale),f.level(subDiag,fineScale),pressureLinks,sweeps,remapping,&work});
        work.finish();
        if(done){
            timer.lap(c.cost.solve);
            c.correct();timer.lap(c.cost.correct);audit.sweeps=sweeps;
            return;
        }
    }
    work.finish();
    for(const auto& link:seam){
        rhsBase[link.outer]=c.rhs[link.outer];
        for(int t:link.inner)original[t]=f.rhs[t];
    }
    // Block Gauss-Seidel. Exchange pressure data between short runs of
    // the normal SIMD/serial red-black solver, not just at step boundaries.
    for(int done=0;done<sweeps;){
        const int batch=std::min(6,sweeps-done);done+=batch;
        for(auto& l:seam){
            float sum=0.f;for(int t:l.inner)sum+=f.p[t];
            c.rhs[l.outer]=rhsBase[l.outer]-sum/6.f;
        }
        c.relax(batch,diag.data());
        for(auto& l:seam)for(int t:l.inner)f.rhs[t]=original[t];
        for(auto& l:seam)for(int t:l.inner)f.rhs[t]-=(4.f/3.f)*c.p[l.outer];
        f.relax(batch,subDiag.data());
    }
    timer.lap(c.cost.solve);
    c.correct();timer.lap(c.cost.correct);audit.sweeps=sweeps;
}
void FlowPatch::finish(Box& c,bool remapping){
    auto& f=fine;
    double maxStep=0.;
    for(auto& l:seam){
        const int a=l.axis,off=l.sign<0?f.stride[a]:0;
        for(int t:l.inner){
            // correct() already applied -Pf, assuming a zero ghost value.
            f.u[a][t+off]+=l.sign*((4.f/3.f)*c.p[l.outer]+f.p[t]/3.f);
            maxStep=std::max(maxStep,std::abs(double(2.f*c.p[l.outer]-f.p[t]))*f.pa);
        }
    }
    // Each interior face is the low face of exactly one covered cell.
    // On the outside only, write the extra high face. No two jobs write
    // the same face. Retain the original double-precision summation order.
    slices(int(covered.size()),f.vectorized()&&covered.size()>=8192,[&](int lo,int stop){
        for(int index=lo;index<stop;index++){
            const auto [q,t,hi]=covered[index];
            auto axis=[&](int a,int s,int r){
                const float* v=f.u[a].data()+t;
                auto mean=[&](int n){return float(.25*(double(v[n])+v[n+s]+v[n+r]+v[n+s+r]));};
                c.u[a][q]=mean(0);
                if(hi&(1u<<a))c.u[a][q+c.stride[a]]=mean(2*f.stride[a]);
            };
            const int y=f.stride[1],z=f.stride[2];
            axis(0,y,z);axis(1,z,1);axis(2,1,y);
            if(!remapping){
                const float* p=f.p.data()+t;
                double sum=0.;
                for(int i:{0,1})for(int j:{0,y})for(int k:{0,z})sum+=p[i+j+k];
                c.p[q]=float(sum/16.);
            }
        }
    });
    halo(c);
    if(remapping)c.p.swap(saved);
    double norm=0.;
    for(int q:exterior){const double r=divergence(c,q);norm+=r*r;}
    audit.exteriorAfter=std::sqrt(norm/exterior.size())/c.dx;
    audit.pressureStep=maxStep;
    audit.mismatch=fluxError(c);
}
FlowPatch::Seam FlowPatch::sample(const Box& c,size_t index)const{
    check(c);
    const auto& l=seam.at(index);
    Seam s{l.axis,l.sign,c.u[l.axis][l.normal],{}};
    const int off=l.sign<0?fine.stride[l.axis]:0;
    for(int i=0;i<4;i++)s.children[i]=fine.u[l.axis][l.inner[i]+off];
    return s;
}
double FlowPatch::fluxError(const Box& c)const{
    check(c);
    double maxError=0.;
    for(const auto& l:seam){
        double d=c.u[l.axis][l.normal];
        const int off=l.sign<0?fine.stride[l.axis]:0;
        for(int t:l.inner)d-=.25*fine.u[l.axis][t+off];
        maxError=std::max(maxError,std::abs(d));
    }
    return maxError;
}
double FlowPatch::condition(Box& c,Box::Boundary wall,int iterations){
    check(c);
    if(iterations<1||iterations>200)throw std::invalid_argument("patch sweeps");
    Box::Report bounds{};fine.impose(wall,bounds);
    for(auto b:{&fine,&c}){
        std::fill(b->p.begin(),b->p.end(),0.f);b->lastDt=0.;
    }
    Box::Peer peer{*this,c};
    const auto out=fine.project(1.,1.,{},iterations,nullptr,{},1.,&peer);
    for(auto b:{&fine,&c}){
        std::fill(b->p.begin(),b->p.end(),0.f);b->lastDt=0.;
    }
    return out.after;
}
FlowBox::Transfer FlowPatch::remap(Box& c,std::span<const unsigned char> body,int iterations,Box::Field labels){
    check(c);clearFaces(body);Box::Peer peer{*this,c};
    return fine.remapImpl(body,iterations,labels,&peer);
}
FlowBox::Report FlowPatch::advance(Box& c,V wind,double rho,double dt,V pivot,int iterations,Box::Skin skin){
    check(c);Box::Peer peer{*this,c};
    const auto a=fine.advanceImpl(wind,rho,dt,pivot,iterations,skin,&peer);
    c.lastWind=wind;
    return a;
}
