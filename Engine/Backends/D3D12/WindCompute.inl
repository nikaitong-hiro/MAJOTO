    struct Domain {
        UINT n,base,nx,ny,nz,velocity,flags,sites;
        UINT meter,walls,samples,joins,links,parentY,parentZ,mode;
        UINT low[3],split;
        float ambient[3],edge,interval,rescale;
        UINT lastStep,spare;
    };
    static_assert(sizeof(Domain)==28*sizeof(UINT));

    // Independent resources keep the ordinary solver's cached pressure
    // and remapping scratch valid when this batch is interleaved with it.
    void runWind(Batch& batch){
        auto time=Clock::now();
        auto lap=[&](double& value){
            auto now=Clock::now();value+=std::chrono::duration<double,std::milli>(now-time).count();time=now;
        };
        const bool two=bool(batch.joins);
        auto width=[](const Batch::Grid& a){
            const UINT n=words({a.size,a.pressure,a.before,a.inverse});
            for(auto axis:a.velocity)if(axis.size()!=n)throw std::invalid_argument("wind velocity pitch");
            if(a.closed.size()!=n)throw std::invalid_argument("wind flags");
            return n;
        };
        auto& w=field;
        const UINT s=width(batch.outer),n=s+(two?width(batch.inner):0);
        const bool change=w.last!=batch.joins||w.total!=n||w.split!=s;
        if(change){
            w.valid=false;w.coefficients.resize(n);
            w.split=s;w.total=n;w.pack(batch.joins.get());w.last=batch.joins;
        }
        const UINT innerStart=two?s:0;
        const UINT nw=UINT(batch.wall.size()),nm=UINT(batch.mac.size());
        if(batch.sweeps<1||batch.sweeps>200||!batch.next||
           nw>6*(n-innerStart)||nm>3*(n-innerStart))throw std::invalid_argument("wind request");
        const UINT u=3*n+UINT(w.packed.size())+w.coarseLinks.rows+w.fineLinks.rows;
        const UINT flags=u+7*n,sites=flags+(n+3)/4,meter=sites+nw+nm;
        const UINT probe=3+nw+2*nm,space=meter+probe,readWords=std::max(probe,1+5*n);
        if(w.capacity<space||w.readCapacity<readWords){
            w.valid=false;
            w.capacity=std::max(space,UINT(w.capacity+w.capacity/8));
            w.readCapacity=std::max(readWords,UINT(w.readCapacity+w.readCapacity/8));
            w.data=buffer(w.capacity,D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_COMMON);
            w.up=buffer(w.capacity,D3D12_HEAP_TYPE_UPLOAD,D3D12_RESOURCE_STATE_GENERIC_READ);
            w.down=buffer(w.readCapacity,D3D12_HEAP_TYPE_READBACK,D3D12_RESOURCE_STATE_COPY_DEST);
        }
        w.sites.resize(nw+nm);
        for(UINT i=0;i<nw;i++)w.sites[i]=batch.wall[i]+innerStart;
        for(UINT i=0;i<nm;i++){
            UINT key=batch.mac[i],layerWords=n-innerStart;
            w.sites[nw+i]=key/layerWords*n+innerStart+key%layerWords;
        }
        auto domain=[&](const Batch::Grid& g,UINT offset){
            const auto [x,y,z]=g.size;
            const UINT py=batch.outer.size[0]+2;
            return Domain{n,offset,UINT(x),UINT(y),UINT(z),u,flags,sites,meter,nw,nm,w.coarseLinks.words,
                w.coarseLinks.rows,py,py*UINT(batch.outer.size[1]+2),0,
                {UINT(batch.low[0]),UINT(batch.low[1]),UINT(batch.low[2])},s,
                {batch.ambient[0],batch.ambient[1],batch.ambient[2]},offset?0.f:batch.edge,0,1,0,0};
        };
        auto co=domain(batch.outer,0),fi=two?domain(batch.inner,s):co;
        std::vector<float> reactions(nm);
        const UINT axisLimit=128*65535;
        if(nw>axisLimit||nm>axisLimit)throw std::invalid_argument("wind contact count");
        auto transitionField=[&](D3D12_RESOURCE_STATES from,D3D12_RESOURCE_STATES to){
            D3D12_RESOURCE_BARRIER b{};b.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            b.Transition={w.data.Get(),D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,from,to};
            cmd->ResourceBarrier(1,&b);
        };
        auto barrierField=[&](){
            D3D12_RESOURCE_BARRIER b{};b.Type=D3D12_RESOURCE_BARRIER_TYPE_UAV;b.UAV.pResource=w.data.Get();
            cmd->ResourceBarrier(1,&b);++stats.windDispatches;
        };
        auto dispatch=[&](const auto& kernel,const Domain& g,UINT groups=0,UINT ratio=1){
            cmd->SetPipelineState(kernel.Get());cmd->SetComputeRoot32BitConstants(0,28,&g,0);
            if(groups)cmd->Dispatch(groups,1,1);
            else cmd->Dispatch((g.nx/ratio+7)/8,(g.ny/ratio+3)/4,(g.nz/ratio+3)/4);
            barrierField();
        };
        auto both=[&](const auto& kernel){dispatch(kernel,co);if(two)dispatch(kernel,fi);};
        auto seam=[&](UINT mode){
            auto g=fi;g.mode=mode;
            dispatch(w.interfaceFaces,g,(g.links+127)/128);
        };
        auto exchange=[&](const auto& kernel,Stream links,bool first){
            Params p{n,0,0,0,0,0,links.words,links.rows,links.scratch,UINT(first),0};
            cmd->SetPipelineState(kernel.Get());cmd->SetComputeRoot32BitConstants(0,11,&p,0);
            cmd->Dispatch((links.rows+127)/128,1,1);barrierField();
        };
        auto sweeps=[&](const Domain& g,int steps){
            Params p{n,g.base,g.nx,g.ny,g.nz,0,0,0,0,0,0};
            cmd->SetPipelineState(sweep.Get());cmd->SetComputeRoot32BitConstants(0,11,&p,0);
            for(int i=0;i<steps*2;i++){
                if(i)cmd->SetComputeRoot32BitConstant(0,UINT(i&1),5);
                cmd->Dispatch((g.nx+31)/32,(g.ny+3)/4,(g.nz+1)/2);
                barrierField();
            }
        };
        auto projectField=[&](){
            if(!two)sweeps(co,batch.sweeps);
            else for(int k=0;k<batch.sweeps;k+=6){
                int steps=std::min(6,batch.sweeps-k);
                exchange(coarse,w.coarseLinks,k==0);sweeps(co,steps);
                exchange(fine,w.fineLinks,k==0);sweeps(fi,steps);
            }
        };
        // An initial derivative pass selects the first adaptive interval.
        // Each intermediate completion exposes only sparse wall data and
        // the CFL maxima. The complete state crosses back exactly once.
        Batch::Step advance{};
        for(int tick=0;tick<=64;++tick){
            const bool initial=tick==0,final=advance.last;
            const UINT zeros=initial?3:2;
            D3D12_RANGE empty{0,0};void* address{};
            check(w.up->Map(0,&empty,&address),"map wind inputs");
            auto uploadWords=static_cast<UINT*>(address);
            // The previous field readback is still intact at entry. Verify
            // every reused bit. Sharing a solver across grids or restoring
            // a snapshot needs no caller-supplied generation number.
            struct Span {UINT start,length;};
            std::array<Span,16> copies{};
            size_t copyCount=0;
            const UINT editStart=u+3*n; // derivatives are dead before the first dispatch
            if(initial){
                const bool reuse=w.valid;
                w.valid=false;
                w.edits.clear();
                auto dense=[&](UINT at,const void* source,UINT len){
                    memcpy(uploadWords+at,source,4ull*len);
                    copies[copyCount++]={at,len};
                };
                void* reference{};
                if(reuse){
                    D3D12_RANGE touched{4,4ull*(1+4*n)};
                    check(w.down->Map(0,&touched,&reference),"wind history map");
                    ++stats.windReuse;
                }
                struct Reference {
                    ID3D12Resource* buffer;
                    ~Reference(){if(buffer){D3D12_RANGE noWrite{};buffer->Unmap(0,&noWrite);}}
                } oldMapping{reuse?w.down.Get():nullptr};
                const auto* old=static_cast<const float*>(reference);
                auto delta=[&](UINT at,std::span<const float> src,UINT start,bool diag){
                    const UINT size=UINT(src.size());
                    const size_t mark=w.edits.size();
                    auto full=[&](){
                        w.edits.resize(mark);
                        dense(at,src.data(),size);
                        if(diag)memcpy(w.coefficients.data()+start,src.data(),size*4ull);
                    };
                    stats.windWords+=size;
                    if(!reuse){full();return;}
                    const float* ref=diag?w.coefficients.data()+start:old+1+start;
                    // Reject widespread changes early. This sample can only
                    // force a dense transfer, never skip a comparison.
                    if(!diag&&at>=u&&size>=4096){
                        int changed=0;
                        for(UINT i=0;i<size;i+=size/64)
                            if(std::bit_cast<UINT>(src[i])!=std::bit_cast<UINT>(ref[i])&&++changed>6){
                                full();return;
                            }
                    }
                    constexpr UINT block=256;
                    for(UINT i=0;i<size;i+=block){
                        UINT len=std::min(block,size-i);
                        if(!memcmp(src.data()+i,ref+i,4ull*len))continue;
                        if(!changedWords(w.edits,mark+size/32,at,src.data(),ref,i,i+len)){full();return;}
                        if(diag)memcpy(w.coefficients.data()+start+i,src.data()+i,4ull*len);
                    }
                    stats.windSaved+=size*4ull-8ull*(w.edits.size()-mark);
                };
                auto stage=[&](Batch::Grid& g,UINT off){
                    delta(off,g.pressure,off,false);
                    delta(2*n+off,g.inverse,off,true);
                    memcpy(reinterpret_cast<unsigned char*>(uploadWords+flags)+off,g.closed.data(),g.closed.size());
                    for(int a=0;a<3;a++)delta(u+a*n+off,g.velocity[a],n+a*n+off,false);
                };
                stage(batch.outer,0);if(two)stage(batch.inner,s);
                if(two&&!reuse)dense(3*n,w.packed.data(),UINT(w.packed.size()));
                if(!w.sites.empty())memcpy(uploadWords+sites,w.sites.data(),w.sites.size()*4);
                if(!w.edits.empty()){
                    dense(editStart,w.edits.data(),UINT(w.edits.size()*2));
                    stats.windEdits+=w.edits.size();
                }
            }else if(nm)memcpy(uploadWords+meter+3+nw+nm,reactions.data(),nm*4ull);
            memset(uploadWords+meter,0,zeros*4ull);
            w.up->Unmap(0,nullptr);
            lap(stats.windStageMs);
            check(allocator->Reset(),"wind allocator");
            check(cmd->Reset(allocator.Get(),nullptr),"wind list");
            transitionField(D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_COPY_DEST);
            auto copy=[&](UINT at,UINT words){
                if(words)cmd->CopyBufferRegion(w.data.Get(),4ull*at,w.up.Get(),4ull*at,4ull*words);
                stats.windUpload+=4ull*words;
            };
            if(initial){
                for(size_t i=0;i<copyCount;i++)copy(copies[i].start,copies[i].length);
                copy(flags,meter+zeros-flags);
            }else{
                copy(meter,zeros);copy(meter+3+nw+nm,nm);
                stats.windReactions+=4ull*nm;
            }
            transitionField(D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            cmd->SetComputeRootSignature(signature.Get());
            cmd->SetComputeRootUnorderedAccessView(1,w.data->GetGPUVirtualAddress());
            if(initial&&!w.edits.empty()){
                Params p{n,0,0,0,0,0,editStart,UINT(w.edits.size()),0,0,0};
                cmd->SetPipelineState(scatter.Get());cmd->SetComputeRoot32BitConstants(0,11,&p,0);
                cmd->Dispatch((p.count+127)/128,1,1);barrierField();
            }
            if(!initial){
                if(nm){auto g=fi;g.mode=1;dispatch(w.contacts,g,(nm+127)/128);}
                co.interval=advance.outerInterval;co.rescale=advance.outerScale;
                fi.interval=advance.innerInterval;fi.rescale=advance.innerScale;
                co.lastStep=fi.lastStep=UINT(final);
                both(w.transport);both(w.divergence);
                projectField();
                both(w.correctVelocity);
                if(two){seam(2);dispatch(w.mergeCells,fi,0,2);}
                dispatch(w.peakVelocity,two?fi:co);
            }
            if(two)seam(0);
            if(!final){
                both(w.derivative);
                if(two)seam(1);
                if(nm||nw)dispatch(w.contacts,fi,(std::max(nm,nw)+127)/128);
            }
            transitionField(D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COPY_SOURCE);
            auto read=[&](UINT dst,UINT src,UINT words){
                cmd->CopyBufferRegion(w.down.Get(),4ull*dst,w.data.Get(),4ull*src,4ull*words);
                stats.windDownload+=4ull*words;
            };
            if(final){
                read(0,meter+2,1);read(1,0,n);read(1+n,u,3*n);read(1+4*n,u+6*n,n);
                stats.windFieldRead+=4ull*(1+5*n);
            }else{
                read(0,meter,probe);stats.windSamples+=4ull*probe;
            }
            transitionField(D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_COMMON);
            check(cmd->Close(),"wind submit");
            ID3D12CommandList* lists[]{cmd.Get()};queue->ExecuteCommandLists(1,lists);
            check(queue->Signal(fence.Get(),++serial),"wind signal");
            lap(stats.windIssueMs);
            if(!initial&&batch.account){
                batch.account->finish();
                ++stats.windAccounts;
                lap(stats.windAccountMs);
            }
            if(fence->GetCompletedValue()<serial){
                check(fence->SetEventOnCompletion(serial,event),"wind fence");
                if(WaitForSingleObject(event,INFINITE)!=WAIT_OBJECT_0)throw std::runtime_error("wind wait");
            }
            if(fence->GetCompletedValue()==UINT64_MAX)check(device->GetDeviceRemovedReason(),"wind device");
            ++stats.windSyncs;
            lap(stats.windWaitMs);
            D3D12_RANGE range{0,4ull*(final?1+5*n:probe)};
            check(w.down->Map(0,&range,&address),"map wind results");
            struct Unmap {
                ID3D12Resource* resource;
                ~Unmap(){D3D12_RANGE empty{};resource->Unmap(0,&empty);}
            } unmap{w.down.Get()};
            const float* data=static_cast<float*>(address);
            if(final){
                if(!std::isfinite(data[0]))throw std::runtime_error("wind field overflow");
                auto commit=[&](Batch::Grid& g,UINT off){
                    const size_t bytes=g.pressure.size_bytes();
                    memcpy(g.pressure.data(),data+1+off,bytes);
                    for(int a=0;a<3;a++)memcpy(g.velocity[a].data(),data+1+n+a*n+off,bytes);
                    memcpy(g.before.data(),data+1+4*n+off,bytes);
                };
                batch.peakSquared=data[0];
                commit(batch.outer,0);if(two)commit(batch.inner,s);
                w.valid=true;
                ++stats.batches;stats.windSteps+=tick;lap(stats.windReadMs);
                return;
            }
            if(!std::isfinite(data[0]+data[1])||tick==64)throw std::runtime_error("wind CFL limit");
            if(nm)memcpy(reactions.data(),data+3+nw+nm,nm*4ull);
            lap(stats.windReadMs);
            advance=batch.next({data[0],data[1],{data+3,nw},{data+3+nw,nm},reactions});
            lap(stats.windContactMs);
        }
        throw std::runtime_error("wind stage budget");
    }
public:
    bool windEnabled()const noexcept override{
        std::scoped_lock lock(mutex);
        return stats.ready&&stats.windReady;
    }
    bool advanceWind(Batch& batch)noexcept override{
        std::scoped_lock lock(mutex);
        if(stats.ready&&stats.windReady){
            try{runWind(batch);return true;}
            catch(const std::exception& e){stats.ready=stats.windReady=false;stats.reason=e.what();}
        }
        ++stats.windFailed;return false;
    }
