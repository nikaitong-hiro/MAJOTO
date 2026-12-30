#include "RHI/PressureCompute.hpp"
#include "Physics/WindBatch.hpp"
#include "Wind_derivative.hpp"
#include "Wind_contacts.hpp"
#include "Wind_transport.hpp"
#include "Wind_divergence.hpp"
#include "Wind_correctVelocity.hpp"
#include "Wind_peakVelocity.hpp"
#include "Wind_interfaceFaces.hpp"
#include "Wind_mergeCells.hpp"
#include <Windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <algorithm>
#include <bit>
#if defined(_M_X64) || defined(__SSE2__)
#include <emmintrin.h>
#endif
#include <cmath>
#include <chrono>
#include "Pressure_prepare.hpp"
#include "Pressure_scatter.hpp"
#include <cstring>
#include <mutex>
#include <stdexcept>
#include <string>
#include "Pressure_iterate.hpp"
#include "Pressure_restrictRhs.hpp"
#include "Pressure_prolongRhs.hpp"

namespace ge::rhi {
namespace {
using Microsoft::WRL::ComPtr;
using Resource=ComPtr<ID3D12Resource>;
using Clock=std::chrono::steady_clock;
void check(HRESULT hr,const char* at){
    if(FAILED(hr))throw std::runtime_error(std::string(at)+" HRESULT "+std::to_string(long(hr)));
}
// Emit bitwise differences in increasing address order. A differing
// block usually contains just one changed pressure/velocity word. Never
// use floating point equality here: e.g. +0 and -0 are different images.
bool changedWords(std::vector<std::array<UINT,2>>& out,size_t limit,UINT base,
                  const float* src,const float* ref,UINT begin,UINT end){
    UINT j=begin;
#if defined(_M_X64) || defined(__SSE2__)
    for(;j+4<=end;j+=4){
        const auto a=_mm_castps_si128(_mm_loadu_ps(src+j));
        const auto b=_mm_castps_si128(_mm_loadu_ps(ref+j));
        unsigned bits=unsigned(_mm_movemask_ps(_mm_castsi128_ps(_mm_cmpeq_epi32(a,b))))^15u;
        for(;bits;bits&=bits-1){
            if(out.size()>=limit)return false;
            const UINT at=j+std::countr_zero(bits);
            out.push_back({base+at,std::bit_cast<UINT>(src[at])});
        }
    }
#endif
    for(;j<end;++j){
        const UINT value=std::bit_cast<UINT>(src[j]);
        if(value==std::bit_cast<UINT>(ref[j]))continue;
        if(out.size()>=limit)return false;
        out.push_back({base+j,value});
    }
    return true;
}
struct Stream {
    UINT words{},rows{},scratch{};
};
struct Params {
    UINT n,base,x,y,z,colour,records,count,scratch,first,pressureBase;
};
static_assert(sizeof(Params)==44);
struct SeamIndex {
    std::shared_ptr<const physics::PressureSolver::Layout> last;
    UINT split{},total{};
    Stream coarseLinks{},fineLinks{};
    std::vector<UINT> packed;
    // Convert the seam into two single-writer adjacency tables. The fine
    // table merges shared cells at edges without floating-point atomics.
    void pack(const physics::PressureSolver::Layout* listPtr){
        packed.clear();coarseLinks={};fineLinks={};
        if(!listPtr)return;
        const auto& list=*listPtr;
        if(list.empty()||list.size()>split)throw std::invalid_argument("pressure joins");
        std::vector<UINT> slot(total-split);
        std::vector<unsigned char> used(split);
        std::vector<std::array<UINT,4>> rows;
        rows.reserve(4*list.size());
        for(auto& r:list){
            UINT cell=UINT(r.outer);
            if(!cell||cell>=split||used[cell]++)throw std::invalid_argument("outer join index");
            packed.push_back(cell);
            for(auto inner:r.inner){
                UINT i=UINT(inner);
                if(!i||i>=slot.size())throw std::invalid_argument("inner join index");
                packed.push_back(i+split);
                if(!slot[i]){
                    rows.push_back({i+split,cell,0,0});
                    slot[i]=UINT(rows.size());
                }else{
                    auto& row=rows[slot[i]-1];
                    if(row[3])throw std::invalid_argument("overlapping seam");
                    row[row[2]?3:2]=cell;
                }
            }
        }
        coarseLinks={3*total,UINT(list.size()),0};
        fineLinks={3*total+UINT(packed.size()),UINT(rows.size()),0};
        for(const auto& row:rows)packed.insert(packed.end(),row.begin(),row.end());
        coarseLinks.scratch=3*total+UINT(packed.size());
        fineLinks.scratch=coarseLinks.scratch+coarseLinks.rows;
    }
};
class Compute final:public physics::PressureSolver, private SeamIndex {
    mutable std::mutex mutex;
    Status stats{};
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12Fence> fence;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> cmd;
    ComPtr<ID3D12RootSignature> signature;
    ComPtr<ID3D12PipelineState> sweep,coarse,fine,prepare,scatter;
    HANDLE event{};
    UINT64 serial{};
    Resource gpu,upload,download;
    UINT capacity{},pressureCapacity{};
    float* cpu{};
    void* readback{};
    bool valid{};
    std::vector<float> previous,zero;
    std::vector<std::array<UINT,2>> edits;
    using Batch=physics::WindBatch;
    struct WindStorage:SeamIndex {
        Resource data,up,down;
        UINT capacity{},readCapacity{};
        std::vector<UINT> sites;
        std::vector<float> coefficients;
        std::vector<std::array<UINT,2>> edits;
        bool valid{};
        ComPtr<ID3D12PipelineState> derivative;
        ComPtr<ID3D12PipelineState> contacts;
        ComPtr<ID3D12PipelineState> transport;
        ComPtr<ID3D12PipelineState> divergence;
        ComPtr<ID3D12PipelineState> correctVelocity;
        ComPtr<ID3D12PipelineState> peakVelocity;
        ComPtr<ID3D12PipelineState> interfaceFaces;
        ComPtr<ID3D12PipelineState> mergeCells;
    } field;
    void open(bool wind){
        ComPtr<IDXGIFactory6> factory;
        check(CreateDXGIFactory2(0,IID_PPV_ARGS(&factory)),"pressure factory");
        for(UINT k=0;;k++){
            ComPtr<IDXGIAdapter1> adapter;
            auto hr=factory->EnumAdapterByGpuPreference(k,DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,IID_PPV_ARGS(&adapter));
            if(hr==DXGI_ERROR_NOT_FOUND)break;
            check(hr,"pressure enumeration");
            DXGI_ADAPTER_DESC1 info{};check(adapter->GetDesc1(&info),"pressure adapter");
            if(info.Flags&DXGI_ADAPTER_FLAG_SOFTWARE)continue;
            if(FAILED(D3D12CreateDevice(adapter.Get(),D3D_FEATURE_LEVEL_12_0,IID_PPV_ARGS(&device))))continue;
            D3D12_FEATURE_DATA_SHADER_MODEL sm{D3D_SHADER_MODEL_6_2};
            if(FAILED(device->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL,&sm,sizeof(sm)))||sm.HighestShaderModel<D3D_SHADER_MODEL_6_2){
                device.Reset();continue;
            }
            char label[1024]{};
            WideCharToMultiByte(CP_UTF8,0,info.Description,-1,label,sizeof(label),nullptr,nullptr);
            stats.adapter=label;break;
        }
        if(!device)throw std::runtime_error("no D3D12 hardware with SM6.2");
        constexpr auto type=D3D12_COMMAND_LIST_TYPE_COMPUTE;
        D3D12_COMMAND_QUEUE_DESC q{};q.Type=type;
        check(device->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)),"pressure queue");
        check(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)),"pressure fence");
        check(device->CreateCommandAllocator(type,IID_PPV_ARGS(&allocator)),"pressure allocator");
        check(device->CreateCommandList(0,type,allocator.Get(),nullptr,IID_PPV_ARGS(&cmd)),"pressure list");
        check(cmd->Close(),"pressure list close");
        D3D12_ROOT_PARAMETER root[2]{};
        root[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        root[0].Constants={0,0,28};
        root[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_UAV;root[1].Descriptor={0,0};
        D3D12_ROOT_SIGNATURE_DESC d{};d.NumParameters=2;d.pParameters=root;
        ComPtr<ID3DBlob> blob;
        check(D3D12SerializeRootSignature(&d,D3D_ROOT_SIGNATURE_VERSION_1,&blob,nullptr),"serialize pressure signature");
        check(device->CreateRootSignature(0,blob->GetBufferPointer(),blob->GetBufferSize(),IID_PPV_ARGS(&signature)),"pressure signature");
        auto make=[&](auto& pso,const auto& code){
            D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
            desc.pRootSignature=signature.Get();desc.CS={code,sizeof(code)};
            check(device->CreateComputePipelineState(&desc,IID_PPV_ARGS(&pso)),"pressure pipeline");
        };
        make(prepare,pressure_prepare);make(scatter,pressure_scatter);
        make(sweep,pressure_iterate);make(coarse,pressure_restrictRhs);make(fine,pressure_prolongRhs);
        event=CreateEventW(nullptr,FALSE,FALSE,nullptr);
        if(!event)throw std::runtime_error("pressure event");
        stats.ready=true;
        if(wind){
            D3D12_FEATURE_DATA_D3D12_OPTIONS support{};
            check(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS,&support,sizeof(support)),"wind shader features");
            if(!support.DoublePrecisionFloatShaderOps)throw std::runtime_error("wind needs FP64 restriction");
            make(field.derivative,wind_derivative);
            make(field.contacts,wind_contacts);
            make(field.transport,wind_transport);
            make(field.divergence,wind_divergence);
            make(field.correctVelocity,wind_correctVelocity);
            make(field.peakVelocity,wind_peakVelocity);
            make(field.interfaceFaces,wind_interfaceFaces);
            make(field.mergeCells,wind_mergeCells);
            stats.windReady=true;
        }
    }
    Resource buffer(UINT words,D3D12_HEAP_TYPE type,D3D12_RESOURCE_STATES initial){
        D3D12_HEAP_PROPERTIES heap{};heap.Type=type;heap.CreationNodeMask=heap.VisibleNodeMask=1;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;desc.Width=UINT64(words)*4;
        desc.Height=desc.DepthOrArraySize=desc.MipLevels=1;
        desc.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;desc.SampleDesc.Count=1;
        if(type==D3D12_HEAP_TYPE_DEFAULT)desc.Flags=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        Resource target;
        check(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,initial,nullptr,IID_PPV_ARGS(&target)),"pressure buffer");
        return target;
    }
    static UINT words(const Level& a){
        const auto [x,y,z]=a.size;
        if(x<4||y<4||z<4||x>192||y>192||z>192||x*y*z>2000000)throw std::invalid_argument("pressure size");
        auto n=UINT((x+2)*(y+2)*(z+2));
        if(a.p.size()!=n||a.rhs.size()!=n||a.inverse.size()!=n)throw std::invalid_argument("pressure pitch");
        return n;
    }
    void transition(D3D12_RESOURCE_STATES from,D3D12_RESOURCE_STATES to){
        D3D12_RESOURCE_BARRIER b{};b.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition={gpu.Get(),D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,from,to};
        cmd->ResourceBarrier(1,&b);
    }
    void barrier(){
        D3D12_RESOURCE_BARRIER b{};b.Type=D3D12_RESOURCE_BARRIER_TYPE_UAV;b.UAV.pResource=gpu.Get();
        cmd->ResourceBarrier(1,&b);
    }
    void execute(const Call& request){
        auto start=Clock::now();
        const auto& a=request.outer;const auto& b=request.inner;
        if(request.sweeps<1||request.sweeps>200||bool(request.joins)!=!b.p.empty())throw std::invalid_argument("pressure call");
        const UINT s=words(a),n=s+(request.joins?words(b):0);
        const bool layout=last!=request.joins||split!=s||total!=n;
        if(layout){
            split=s;total=n;pack(request.joins.get());last=request.joins;stats.layoutChanges++;
            previous.resize(n);zero.resize(n);valid=false;
            // Physical pressure, divergence, diagonal, joins and scratch,
            // transient pressure, plus 2 words per sparse edit (<= 3*n/32).
            const UINT space=4*n+UINT(packed.size())+coarseLinks.rows+fineLinks.rows+n/4;
            if(space>capacity||n>pressureCapacity){
                capacity=std::max(capacity,space);pressureCapacity=std::max(n,pressureCapacity);
                gpu=buffer(capacity,D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_COMMON);
                if(upload)upload->Unmap(0,nullptr);
                upload=buffer(capacity,D3D12_HEAP_TYPE_UPLOAD,D3D12_RESOURCE_STATE_GENERIC_READ);
                if(download)download->Unmap(0,nullptr);
                download=buffer(2*pressureCapacity,D3D12_HEAP_TYPE_READBACK,D3D12_RESOURCE_STATE_COPY_DEST);
                D3D12_RANGE range{0,0};void* mapped{};
                check(upload->Map(0,&range,&mapped),"pressure upload");
                cpu=static_cast<float*>(mapped);
                // Map once, read only after the matching fence. A transient
                // solve cannot overwrite the last physical reference image.
                check(download->Map(0,nullptr,&readback),"pressure read");
            }
        }
        const UINT scratchP=3*n+UINT(packed.size())+coarseLinks.rows+fineLinks.rows;
        const UINT changes=scratchP+n;
        const UINT baseP=request.transient?scratchP:0;
        const UINT readStart=request.transient?pressureCapacity:0;
        const float* old=static_cast<const float*>(readback);
        struct Copy {UINT at,words;};
        std::array<Copy,8> ranges{};
        UINT count=0;
        edits.clear();
        auto dense=[&](UINT at,const void* src,UINT length,std::uint64_t& metric){
            // Join adjacent transfers without widening any dirty interval.
            memcpy(cpu+at,src,4ull*length);
            metric+=4ull*length;
            if(count&&ranges[count-1].at+ranges[count-1].words==at)ranges[count-1].words+=length;
            else ranges[count++]={at,length};
        };
        // Skip equal blocks at full memory bandwidth. Verify each changed
        // block bit-for-bit against the predicted GPU value, including -0.
        // A dense change cancels only records for its own interval.
        auto delta=[&](UINT at,std::span<const float> src,const float* ref,float factor,std::uint64_t& metric,float* mirror=nullptr){
            const size_t startIndex=edits.size();
            const size_t limit=startIndex+src.size()/32;
            constexpr UINT block=256;
            for(UINT i=0;i<src.size();i+=block){
                UINT len=std::min(block,UINT(src.size())-i);
                if(factor==1.f){
                    if(!memcmp(src.data()+i,ref+i,4ull*len))continue;
                    if(!changedWords(edits,limit,at,src.data(),ref,i,i+len)){edits.resize(startIndex);return false;}
                    if(mirror)memcpy(mirror+i,src.data()+i,4ull*len);
                    continue;
                }
                for(UINT j=i;j<i+len;j++){
                    UINT value=std::bit_cast<UINT>(src[j]);
                    float pred=ref[j]*factor;
                    if(value==std::bit_cast<UINT>(pred))continue;
                    if(edits.size()>=limit){edits.resize(startIndex);return false;}
                    edits.push_back({at+j,value});
                }
            }
            metric+=8ull*(edits.size()-startIndex);
            return true;
        };
        bool clear=request.transient&&!memcmp(a.p.data(),zero.data(),a.p.size_bytes())&&
                         (!request.joins||!memcmp(b.p.data(),zero.data(),b.p.size_bytes()));
        auto seed=[&](const Level& x,UINT offset){
            float scale=x.scale>0.f&&std::isfinite(x.scale)?x.scale:1.f;
            if(!request.transient&&valid&&delta(offset,x.p,old+offset,scale,stats.seedBytes))return scale;
            dense(baseP+offset,x.p.data(),UINT(x.p.size()),stats.seedBytes);
            return 1.f;
        };
        auto initial=stats.seedBytes;
        float scaleA=clear?1.f:seed(a,0);
        float scaleB=clear||!request.joins?1.f:seed(b,s);
        if(request.transient)++stats.temporary;
        else if(valid&&stats.seedBytes-initial<4ull*n)++stats.warm;
        const bool scale=scaleA!=1.f||scaleB!=1.f;
        if(scale)++stats.rescaled;
        // After a moving boundary edit, divergence is relative to the
        // preserved residual. It is usually nonzero only by the wall.
        size_t mark=edits.size();auto oldBytes=stats.rhsBytes;
        bool sparseRhs=request.transient&&delta(n,a.rhs,zero.data(),1.f,stats.rhsBytes)&&
                         (!request.joins||delta(n+s,b.rhs,zero.data(),1.f,stats.rhsBytes));
        if(!sparseRhs){
            edits.resize(mark);stats.rhsBytes=oldBytes;
            dense(n,a.rhs.data(),s,stats.rhsBytes);
            if(request.joins)dense(n+s,b.rhs.data(),n-s,stats.rhsBytes);
        }
        auto diagonal=[&](const Level& x,UINT offset){
            auto at=previous.data()+offset;
            size_t first=edits.size();
            if(!layout&&delta(2*n+offset,x.inverse,at,1.f,stats.diagBytes,at))
                return first!=edits.size();
            // A dense fallback overwrites any partially advanced mirror.
            dense(2*n+offset,x.inverse.data(),UINT(x.p.size()),stats.diagBytes);
            memcpy(at,x.inverse.data(),x.inverse.size_bytes());
            return true;
        };
        bool changed=diagonal(a,0);
        if(request.joins)changed|=diagonal(b,s);
        if(changed)++stats.coefficientUploads;
        if(layout&&!packed.empty())dense(3*n,packed.data(),UINT(packed.size()),stats.linkBytes);
        if(!edits.empty()){
            std::uint64_t accounted=0; // Already attributed to source fields in delta().
            dense(changes,edits.data(),2*UINT(edits.size()),accounted);
            stats.sparseWrites+=edits.size();
        }
        auto staged=Clock::now();
        check(allocator->Reset(),"pressure allocator reset");
        check(cmd->Reset(allocator.Get(),nullptr),"pressure list reset");
        if(count){
            transition(D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_COPY_DEST);
            for(UINT k=0;k<count;k++){
                auto [at,length]=ranges[k];
                cmd->CopyBufferRegion(gpu.Get(),4ull*at,upload.Get(),4ull*at,4ull*length);
                stats.uploads+=4ull*length;
            }
        }
        transition(count?D3D12_RESOURCE_STATE_COPY_DEST:D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        cmd->SetComputeRootSignature(signature.Get());
        cmd->SetComputeRootUnorderedAccessView(1,gpu->GetGPUVirtualAddress());
        auto apply=[&](ID3D12PipelineState* pipeline,Params params,UINT groups){
            cmd->SetPipelineState(pipeline);
            cmd->SetComputeRoot32BitConstants(0,11,&params,0);
            cmd->Dispatch(groups,1,1);barrier();++stats.dispatches;
        };
        if(clear||scale||sparseRhs){
            Params params{n,s,std::bit_cast<UINT>(scaleA),std::bit_cast<UINT>(scaleB),
                          UINT(sparseRhs),UINT(clear),0,0,0,0,baseP};
            apply(prepare.Get(),params,(n+255)/256);++stats.preparations;
        }
        if(!edits.empty()){
            Params params{n,0,0,0,0,0,changes,UINT(edits.size()),0,0,baseP};
            apply(scatter.Get(),params,(params.count+127)/128);++stats.scatters;
        }
        auto exchange=[&](ID3D12PipelineState* pipeline,Stream links,bool first){
            Params p{n,0,0,0,0,0,links.words,links.rows,links.scratch,UINT(first),baseP};
            cmd->SetPipelineState(pipeline);
            cmd->SetComputeRoot32BitConstants(0,11,&p,0);
            cmd->Dispatch((links.rows+127)/128,1,1);
            barrier();++stats.dispatches;
        };
        auto relax=[&](const Level& g,UINT base,int sweeps){
            const auto [x,y,z]=g.size;
            Params p{n,base,UINT(x),UINT(y),UINT(z),0,0,0,0,0,baseP};
            cmd->SetPipelineState(sweep.Get());cmd->SetComputeRoot32BitConstants(0,11,&p,0);
            for(int i=0;i<2*sweeps;++i){
                if(i)cmd->SetComputeRoot32BitConstant(0,UINT(i&1),5);
                cmd->Dispatch((x+31)/32,(y+3)/4,(z+1)/2);
                barrier();
            }
            stats.dispatches+=2*sweeps;
        };
        if(!request.joins)relax(a,0,request.sweeps);
        else for(int i=0;i<request.sweeps;i+=6){
            const int steps=std::min(6,request.sweeps-i);
            exchange(coarse.Get(),coarseLinks,i==0);relax(a,0,steps);
            exchange(fine.Get(),fineLinks,i==0);relax(b,s,steps);
        }
        transition(D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COPY_SOURCE);
        cmd->CopyBufferRegion(download.Get(),4ull*readStart,gpu.Get(),4ull*baseP,4ull*n);
        transition(D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_COMMON);
        check(cmd->Close(),"pressure submit");
        ID3D12CommandList* lists[]{cmd.Get()};queue->ExecuteCommandLists(1,lists);
        check(queue->Signal(fence.Get(),++serial),"pressure signal");
        auto submitted=Clock::now();
        if(request.residual){request.residual->finish();++stats.reductions;}
        auto reduced=Clock::now();
        if(fence->GetCompletedValue()<serial){
            check(fence->SetEventOnCompletion(serial,event),"pressure fence event");
            if(WaitForSingleObject(event,INFINITE)!=WAIT_OBJECT_0)throw std::runtime_error("pressure wait");
        }
        if(fence->GetCompletedValue()==UINT64_MAX)check(device->GetDeviceRemovedReason(),"pressure device removed");
        auto ready=Clock::now();
        auto result=old+readStart;
        memcpy(a.p.data(),result,4ull*s);
        if(request.joins)memcpy(b.p.data(),result+s,4ull*(n-s));
        if(!request.transient)valid=true;
        stats.downloads+=4ull*n;++stats.completed;
        auto done=Clock::now();
        auto ms=[](auto t){return std::chrono::duration<double,std::milli>(t).count();};
        stats.stageMs+=ms(staged-start);stats.submitMs+=ms(submitted-staged);
        stats.reductionMs+=ms(reduced-submitted);
        stats.waitMs+=ms(ready-reduced);stats.readMs+=ms(done-ready);
        stats.elapsedMs+=ms(done-start);
    }
#include "WindCompute.inl"
public:
    explicit Compute(bool hardware,bool wind){
        if(!hardware){stats.reason="hardware disabled";return;}
        try{open(wind);}catch(const std::exception& e){stats.reason=e.what();}
    }
    ~Compute()override{
        if(download&&readback){D3D12_RANGE empty{};download->Unmap(0,&empty);}
        if(upload&&cpu)upload->Unmap(0,nullptr);
        if(event)CloseHandle(event);
    }
    Status status()const override{
        std::scoped_lock lock(mutex);return stats;
    }
    bool solve(const Call& request)noexcept override{
        std::scoped_lock lock(mutex);
        if(stats.ready){
            try{execute(request);return true;}
            catch(const std::exception& e){stats.ready=false;stats.reason=e.what();}
        }
        ++stats.failed;return false;
    }
};
}
std::shared_ptr<physics::PressureSolver> createPressureCompute(bool hardware,bool wind){
    return std::make_shared<Compute>(hardware,wind);
}
}
