// Local topology repair. A cell contributes only its own pressure row,
// low faces, interior donor and wall list. Changing a voxel invalidates
// those records at itself and at its six face neighbours, never a diagonal.
// Keep the old field untouched until both topology and wall rates validate.
bool FlowBox::prepareLocal(std::span<const unsigned char> body,const Boundary& motion,Transfer& report){
    auto& e=edits;
    const auto [nx,ny,nz]=dim;
    e.changed.clear();
    for(int k=0;k<nz;k++)for(int j=0;j<ny;j++){
        const int q=cell(0,j,k);
        const auto* row=body.data()+(k*ny+j)*nx;
        if(!std::memcmp(solid.data()+q,row,nx))continue;
        for(int i=0;i<nx;i++)if(bool(row[i])!=bool(solid[q+i])){
            if(!i||i==nx-1||j==ny-1||!k||k==nz-1)
                throw std::invalid_argument("moving grid touches open boundary");
            e.changed.push_back(q+i);
        }
    }
    if(e.changed.size()>body.size()/32)return false;
    if(e.changed.empty()){
        if(prescribed)prepareWall(motion,faces,donors,true);
        report.preserved=int(parity[0].size()+parity[1].size());
        return true;
    }
    e.next=solid;e.ring.clear();
    for(int q:e.changed){
        if(solid[q])++report.exposed;else ++report.covered;
        e.next[q]=!solid[q];
        e.ring.push_back(q);
        for(int a=0;a<3;++a){
            // Only the lower Y boundary can touch a solid.
            if(a!=1||q%stride[2]>=2*stride[1])e.ring.push_back(q-stride[a]);
            e.ring.push_back(q+stride[a]);
        }
    }
    std::sort(e.ring.begin(),e.ring.end());
    e.ring.erase(std::unique(e.ring.begin(),e.ring.end()),e.ring.end());
    report.local=true;report.rebuilt=int(e.ring.size());
    return true;
}
void FlowBox::rebuildLocal(){
    auto& e=edits;
    const int sy=stride[1],sz=stride[2],nx=dim[0],ny=dim[1],step[]={1,nx,nx*ny};
    e.cells.clear();e.faces.clear();e.donors.clear();
    for(auto& v:e.parity)v.clear();
    e.cells.reserve(e.ring.size());
    e.faces.reserve(faces.size()+e.ring.size());
    e.donors.reserve(donors.size()+e.changed.size());
    for(int a=0;a<2;a++)e.parity[a].reserve(parity[a].size()+e.ring.size());
    // Merge clean spans without evaluating their stencils. Stable cell,
    // axis, sign and colour order is required by the force reductions.
    size_t iw=0,id=0,ip[2]{};
    auto keep=[&](const auto& old,auto& next,size_t& cursor,int lo,int stop,auto key){
        if(cursor==old.size())return;
        if(key(old[cursor])<lo){
            auto begin=old.begin()+cursor;
            auto end=std::lower_bound(begin,old.end(),lo,[&](const auto& a,int q){return key(a)<q;});
            next.insert(next.end(),begin,end);
            cursor=size_t(end-old.begin());
        }
        while(cursor<old.size()&&key(old[cursor])<stop)++cursor;
    };
    auto merge=[&](int lo,int stop){
        keep(faces,e.faces,iw,lo,stop,[](const Wall& w){return w.fluid;});
        keep(donors,e.donors,id,lo,stop,[](const Interior& d){return d.index;});
        for(int a=0;a<2;a++)keep(parity[a],e.parity[a],ip[a],lo,stop,[](int q){return q;});
    };
    for(size_t i=0;i<e.ring.size();){
        const int lo=e.ring[i++];
        int stop=lo+1;
        while(i<e.ring.size()&&e.ring[i]==stop){++i;++stop;}
        merge(lo,stop);
        for(int q=lo;q<stop;++q){
            const int x=q%sy-1,y=(q%sz)/sy-1,z=q/sz-1;
            const int local=(z*ny+y)*nx+x;
            int degree=6,bits=0;
            unsigned char maskBits=0;
            for(int a=0;a<3;a++){
                const bool lower=e.next[q-stride[a]]!=0;
                if(lower||e.next[q])maskBits|=static_cast<unsigned char>(1<<a);
                if(e.next[q]){
                    if(lower&&(a!=1||y>0))bits|=1<<a;
                    continue;
                }
                for(int s:{-1,1})if(e.next[q+s*stride[a]]){
                    --degree;
                    if(!(a==1&&y==0&&s==-1))
                        e.faces.push_back({q,a,s,point(x,y,z),0.f,local+s*step[a]});
                }
            }
            float value=0.f;
            if(e.next[q])e.donors.push_back({point(x,y,z),q,local,bits});
            else if(degree){value=1.f/float(degree);e.parity[(x+y+z)&1].push_back(q);}
            e.cells.push_back({q,value,maskBits});
        }
    }
    merge(int(p.size()),int(p.size()));
}
void FlowBox::commitLocal(const Boundary& motion,const Transfer& report){
    auto& e=edits;
    faces.swap(e.faces);donors.swap(e.donors);solid.swap(e.next);parity.swap(e.parity);
    obstacles+=report.covered-report.exposed;
    lastDt=0.;
    std::fill(p.begin(),p.end(),0.f);
    for(auto [q,d,bits]:e.cells){
        inv[q]=d;closed[q]=bits;
        for(int a=0;a<3;a++)if(bits&(1<<a))u[a][q]=0.f;
    }
    Report bounds{};
    commitWall(motion,bounds);
}

// Reclassification of a sharp voxel wall at fixed physical time.
// Pressure is the previous physical solve's warm start, not the impulse
// needed to impose the new geometry. Keep those two potentials separate.
FlowBox::Transfer FlowBox::remap(std::span<const unsigned char> body,int iterations,Field relabel){
    return remapImpl(body,iterations,relabel,nullptr);
}
FlowBox::Transfer FlowBox::remapImpl(std::span<const unsigned char> body,int iterations,Field relabel,Peer* peer){
    const auto [nx,ny,nz]=dim;
    if(iterations<1||iterations>200||body.size()!=size_t(nx*ny*nz))
        throw std::invalid_argument("invalid moving grid");
    Transfer report{};
    auto motion=wallMotion;
    if(relabel){
        if(!motion.parts||relabel->owner.size()!=body.size())throw std::invalid_argument("moving labels");
        motion.parts=relabel;
    }
    auto& owner=peer?peer->outer:*this;
    auto& timing=owner.cost;
    FlowTimer timer(bool(owner.solver));
    const bool local=execution!=Execution::serial&&prepareLocal(body,motion,report);
    timer.lap(timing.detect);
    if(local){
        if(!report.local)return report;
        rebuildLocal();
        timer.lap(timing.topology);
        prepareWall(motion,edits.faces,edits.donors,true);
        timer.lap(timing.wall);
    }else{
        // Validate the new exposed surface before mutating the mask. Bounds on
        // velocity are the same as impose(). Only check new obstacle neighbours.
        const auto occupied=[&](int i,int j,int k){return body[(k*ny+j)*nx+i]!=0;};
        for(int k=0;k<nz;++k)for(int j=0;j<ny;++j)for(int i=0;i<nx;++i){
            const int q=cell(i,j,k);
            if(occupied(i,j,k)){
                if(!i||i==nx-1||j==ny-1||!k||k==nz-1)
                    throw std::invalid_argument("moving grid touches open boundary");
                if(!solid[q])++report.covered;
                if(prescribed&&motion.extendVelocity){
                    if(!motion.parts)checked(motion.at(point(i,j,k)));
                    else for(int a=0;a<3;++a)checked(movingAt(motion,point(i,j,k),a,0.));
                }
                if(prescribed)for(int a=0;a<3;++a)for(int s:{-1,1}){
                    int x=i+(a==0?s:0),y=j+(a==1?s:0),z=k+(a==2?s:0);
                    if(y>=0&&!occupied(x,y,z))checked(movingAt(motion,point(x,y,z),a,-s));
                }
            }else if(solid[q])++report.exposed;
            else if(inv[q]!=0.f)++report.preserved;
        }
        if(!report.exposed&&!report.covered)return report;
        report.rebuilt=int(body.size());
        timer.lap(timing.detect);
    }
    if(owner.solver){
        timing.changedCells+=report.exposed+report.covered;
        timing.rebuiltCells+=report.rebuilt;
        timing.remapCells+=body.size();
        if(local)++timing.localRemaps;else ++timing.fullRemaps;
    }
    // Scratch face arrays are unused between transport steps. Save the
    // pressure potential and divergence on overlapping fluid cells in them.
    auto& history=advected[0];auto& retained=advected[1];
    const auto oldSolid=solid;
    const auto oldClosed=closed;
    const double oldPa=pa,oldDt=lastDt;
    history.swap(p);
    std::fill(retained.begin(),retained.end(),0.f);
    for(const auto& layer:parity){
        slices(int(layer.size()),vectorized()&&layer.size()>=32768,[&](int lo,int hi)noexcept{
            for(int i=lo;i<hi;++i){
                const int q=layer[i];
                retained[q]=(u[0][q+1]-u[0][q])+(u[1][q+stride[1]]-u[1][q])+(u[2][q+stride[2]]-u[2][q]);
            }
        });
    }
    timer.lap(timing.history);
    if(local)commitLocal(motion,report);
    else{
        mask(body);
        Report bounds{};impose(motion,bounds);
    }
    timer.lap(timing.topology);
    // Reference donors must already be fluid on both meshes. Do not fill
    // from another newly exposed cell. A dry pocket has no pressure history.
    report.preserved=int(parity[0].size()+parity[1].size());
    auto recover=[&](int q){
        if(inv[q]==0.f){history[q]=0.f;return;}
        if(!oldSolid[q])return;
        --report.preserved;
        float sum=0.f;int count=0;
        for(int step:stride)for(int r:{q-step,q+step})if(inv[r]!=0.f&&!oldSolid[r]){
            sum+=history[r];++count;
        }
        if(count){history[q]=sum/float(count);++report.interpolated;}
        else history[q]=0.f;
        // Each new free face touches a released cell. Visit it only once.
        for(int a=0;a<3;++a)for(int side:{0,1}){
            const int face=q+side*stride[a],bit=1<<a;
            if((closed[face]&bit)||!(oldClosed[face]&bit))continue;
            if(side&&oldSolid[face])continue;
            float component=0.f;int samples=0;
            for(int step:stride)for(int r:{face-step,face+step}){
                if(((closed[r]|oldClosed[r])&bit)||!inv[r]||!inv[r-stride[a]])continue;
                component+=u[a][r];++samples;
            }
            if(samples)u[a][face]=component/float(samples);
            else{
                // A newly free face with no donor inherits rigid motion.
                auto v=motion.at(point(q%stride[1]-1,(q%stride[2])/stride[1]-1,q/stride[2]-1));
                u[a][face]=float(a==0?v.x:a==1?v.y:v.z);
            }
            ++report.opened;
        }
    };
    if(local){
        for(int q:edits.ring)recover(q);
    }else{
        for(int k=1;k<nz-1;k++)for(int j=0;j<ny-1;j++)for(int i=1;i<nx-1;i++)recover(cell(i,j,k));
    }
    timer.lap(timing.history);
    // The required two-cell collar keeps this one-ring strictly inside
    // the join. Only an initial seed or a dense edit needs a new seam.
    if(peer){
        auto& diagonal=peer->patch.subDiag;
        if(!local)diagonal.clear();
        else if(!diagonal.empty())for(const auto& row:edits.cells)diagonal[row.index]=row.inverse;
    }
    // Newly solid pressure entries must remain zero in both SOR kernels.
    // Pass the old residual only on common cells. The next physical projection
    // still solves the full divergence, including the new wall acceleration.
    const auto correction=project(1.,1.,{},iterations,retained.data(),{},1.,peer);
    report.sweeps=iterations;report.before=correction.before;report.after=correction.after;
    history.swap(p);pa=oldPa;lastDt=oldDt;
    return report;
}
