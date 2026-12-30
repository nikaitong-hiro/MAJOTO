#include "Logic/Numerics.hpp"
#include <Windows.h>
#include <d3d12.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <thread>
#include "NumericBatchShader.hpp"

using Microsoft::WRL::ComPtr;
namespace {
constexpr unsigned count=256,bytes=count*sizeof(float);
using Series=std::array<double,count>;
void check(HRESULT hr){if(FAILED(hr))throw std::runtime_error("D3D12 failure: "+std::to_string(hr));}
void cpu(Series& out,unsigned start,unsigned stride){
    using namespace ge::num;
    for(unsigned i=start;i<count;i+=stride){
        Graph g(1,1./120.,{{"flow",Op::input,flow},{"mass",Op::integral,mass,{0}}});
        for(unsigned t=1;t<=360;++t){
            if(g.commit(t,std::array{Value{double((t*17+i*31)%101)/16.,flow}}))throw std::runtime_error("CPU graph rejected input");
        }
        out[i]=g.read(1).x;
    }
}
Series gpu(){
    ComPtr<ID3D12Device> dev;
    check(D3D12CreateDevice(nullptr,D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&dev)));
    D3D12_ROOT_PARAMETER root{};
    root.ParameterType=D3D12_ROOT_PARAMETER_TYPE_UAV;
    D3D12_ROOT_SIGNATURE_DESC desc{1,&root};
    ComPtr<ID3DBlob> blob;
    check(D3D12SerializeRootSignature(&desc,D3D_ROOT_SIGNATURE_VERSION_1,&blob,nullptr));
    ComPtr<ID3D12RootSignature> signature;
    check(dev->CreateRootSignature(0,blob->GetBufferPointer(),blob->GetBufferSize(),IID_PPV_ARGS(&signature)));
    D3D12_COMPUTE_PIPELINE_STATE_DESC pso{};
    pso.pRootSignature=signature.Get();pso.CS={batch, sizeof(batch)};
    ComPtr<ID3D12PipelineState> pipeline;
    check(dev->CreateComputePipelineState(&pso,IID_PPV_ARGS(&pipeline)));
    auto allocate=[&](bool staging){
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type=staging?D3D12_HEAP_TYPE_READBACK:D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC info{};
        info.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
        info.Width=bytes;info.Height=1;info.DepthOrArraySize=1;info.MipLevels=1;
        info.SampleDesc.Count=1;info.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if(!staging)info.Flags=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        ComPtr<ID3D12Resource> buffer;
        check(dev->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&info,
            staging?D3D12_RESOURCE_STATE_COPY_DEST:D3D12_RESOURCE_STATE_UNORDERED_ACCESS,nullptr,IID_PPV_ARGS(&buffer)));
        return buffer;
    };
    auto output=allocate(false),stage=allocate(true);
    ComPtr<ID3D12CommandQueue> queue;
    D3D12_COMMAND_QUEUE_DESC queueDesc{};
    check(dev->CreateCommandQueue(&queueDesc,IID_PPV_ARGS(&queue)));
    ComPtr<ID3D12CommandAllocator> alloc;
    check(dev->CreateCommandAllocator(queueDesc.Type,IID_PPV_ARGS(&alloc)));
    ComPtr<ID3D12GraphicsCommandList> cmd;
    check(dev->CreateCommandList(0,queueDesc.Type,alloc.Get(),pipeline.Get(),IID_PPV_ARGS(&cmd)));
    cmd->SetComputeRootSignature(signature.Get());
    cmd->SetComputeRootUnorderedAccessView(0,output->GetGPUVirtualAddress());
    cmd->Dispatch(count/64,1,1);
    D3D12_RESOURCE_BARRIER fenceBarrier{};
    fenceBarrier.Transition={output.Get(),0,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COPY_SOURCE};
    cmd->ResourceBarrier(1,&fenceBarrier);cmd->CopyResource(stage.Get(),output.Get());check(cmd->Close());
    ComPtr<ID3D12Fence> fence;
    check(dev->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)));
    ID3D12CommandList* submit[]={cmd.Get()};
    queue->ExecuteCommandLists(1,submit);check(queue->Signal(fence.Get(),1));
    check(fence->SetEventOnCompletion(1,nullptr));check(dev->GetDeviceRemovedReason());
    void* mapped=nullptr;check(stage->Map(0,nullptr,&mapped));
    Series series{};std::copy_n(static_cast<const float*>(mapped),count,series.begin());stage->Unmap(0,nullptr);
    return series;
}
}
int main()try{
    Series reference{},multi{};cpu(reference,0,1);
    {
        std::array<std::jthread,4> threads;
        for(unsigned i=0;i<4;++i)threads[i]=std::jthread(cpu,std::ref(multi),i,4);
    }
    if(reference!=multi)return 1;
    auto device=gpu();
    double worst=0;
    for(unsigned i=0;i<count;++i){
        if(!std::isfinite(device[i]))return 2;
        worst=std::max(worst,std::abs(device[i]-reference[i]));
    }
    std::cout<<"256 series x 360 steps, CPU serial/4-worker identical, D3D12 FP32 max absolute error kg="<<worst<<"\n";
    return worst<=.00005?0:3;
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 4;}
