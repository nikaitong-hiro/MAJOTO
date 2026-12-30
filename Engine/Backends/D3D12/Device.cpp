#include "RHI/Device.hpp"
#include "Clear_vs.hpp"
#include "Clear_ps.hpp"
#include "Reconstruct_ps.hpp"
#include "Defocus_ps.hpp"
#include <Windows.h>
#include <d3d12.h>
#include <d3d12sdklayers.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <algorithm>
#include <bit>
#include <cstring>
#include <format>
#include <map>
#include <mutex>
#include <stdexcept>

namespace ge::rhi {
namespace {
using Microsoft::WRL::ComPtr;
using Resource=ComPtr<ID3D12Resource>;
using Heap=ComPtr<ID3D12DescriptorHeap>;
constexpr UINT frames=3, shadow_size=2048;
constexpr UINT localSlot=2+UINT(std::tuple_size_v<TextureLayers>),atlasSlot=localSlot+1;
constexpr UINT filterSlot=atlasSlot+1,peelSlot=filterSlot+1,secondFilterSlot=peelSlot+1,slots=secondFilterSlot+1;
constexpr bool is_shadow(Pass p){
    return p==Pass::shadow||p==Pass::masked_shadow||p==Pass::filtered_shadow;
}
constexpr auto color_format=DXGI_FORMAT_R8G8B8A8_UNORM;
constexpr auto hdr_format=DXGI_FORMAT_R16G16B16A16_FLOAT;
constexpr UINT ranges=24;
constexpr auto depth_format=DXGI_FORMAT_D32_FLOAT;
using State=D3D12_RESOURCE_STATES;
struct Frame {
    ComPtr<ID3D12CommandAllocator> allocator;
    Resource buffer;
    UINT64 ticket{};
    Resource timestamps,rayScene,rayScratch,rayInstances;
    std::vector<Resource> rayRetired;
    std::vector<std::string> markers;
    std::vector<std::shared_ptr<void>> retained;
};
#include "StreamCache.inl"
struct NativeMesh final : Mesh {
    std::weak_ptr<StreamCache> cache;
    Resource vertices, indices;
    std::map<std::pair<UINT,UINT>,Resource> accel;
    D3D12_VERTEX_BUFFER_VIEW vb{};
    D3D12_INDEX_BUFFER_VIEW ib{};
    UINT count{};
    ~NativeMesh() override {
        if(auto pool=cache.lock()){
            pool->put(std::move(vertices),StreamCache::upload);
            pool->put(std::move(indices),StreamCache::upload);
            for(auto& pair:accel)pool->put(std::move(pair.second),StreamCache::bottom);
        }
    }
};
struct NativeInstances final : InstanceBuffer {
    Resource data;
    D3D12_VERTEX_BUFFER_VIEW vb{};
    UINT count{};
};
struct NativeTexture final : Texture {
    Resource image;
    std::array<Resource,localSlot-2> layers;
    Heap descriptors;
};
struct Attachment {
    Resource color,z,worldZ,multisample;
    Heap sampled, composite, sampleComposite;
    UINT w{},h{};
};
struct NativePipeline final : Pipeline {
    Pass pass{};
    bool instanced{};
    ComPtr<ID3D12PipelineState> state;
};
struct Event {
    HANDLE handle=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    ~Event(){ if(handle) CloseHandle(handle); }
};

std::string narrow(const wchar_t* s) {
    int length=WideCharToMultiByte(CP_UTF8,0,s,-1,nullptr,0,nullptr,nullptr);
    if (length<=0) return {};
    std::string out(length,0);
    WideCharToMultiByte(CP_UTF8,0,s,-1,out.data(),length,nullptr,nullptr);
    out.pop_back();
    return out;
}
void check(HRESULT hr,const char* label,ID3D12Device* device=nullptr) {
    if(SUCCEEDED(hr)) return;
    std::string detail;
    if(hr==DXGI_ERROR_DEVICE_REMOVED || hr==DXGI_ERROR_DEVICE_RESET || hr==DXGI_ERROR_DEVICE_HUNG)
        detail=std::format(" device lost, reason=0x{:08X}",UINT(device?device->GetDeviceRemovedReason():hr));
    if(hr==E_OUTOFMEMORY) detail=" GPU memory allocation failed";
    throw std::runtime_error(std::format("{} failed (0x{:08X}){}",label,UINT(hr),detail));
}
void validate_dxil(Bytes code,const char* stage) {
    UINT n{};
    if(code.size()>=32) std::memcpy(&n,code.data()+24,4);
    if(!n || n!=code.size() || std::memcmp(code.data(),"DXBC",4))
        throw std::invalid_argument(std::string("Invalid DXIL for ")+stage);
}
D3D12_RESOURCE_DESC image_desc(UINT w,UINT h,DXGI_FORMAT fmt,D3D12_RESOURCE_FLAGS flags=D3D12_RESOURCE_FLAG_NONE) {
    D3D12_RESOURCE_DESC d{};
    d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    d.Width=w; d.Height=h; d.MipLevels=1; d.DepthOrArraySize=1;
    d.SampleDesc.Count=1; d.Format=fmt; d.Flags=flags;
    return d;
}
void transition(ID3D12GraphicsCommandList* cmd,ID3D12Resource* obj,State before,State after) {
    D3D12_RESOURCE_BARRIER b{};
    b.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition={obj,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,before,after};
    cmd->ResourceBarrier(1,&b);
}
auto offset(ID3D12DescriptorHeap* h,UINT i,UINT stride) {
    auto out=h->GetCPUDescriptorHandleForHeapStart();
    out.ptr+=SIZE_T(i)*stride;
    return out;
}
class D3D final : public Device {
    ComPtr<IDXGIFactory6> factory_;
    ComPtr<IDXGIAdapter4> adapter_;
    ComPtr<ID3D12Device> gpu_;
    ComPtr<ID3D12InfoQueue> messages_;
    ComPtr<ID3D12CommandQueue> queue_,texture_queue_;
    ComPtr<ID3D12Fence> fence_;
    ComPtr<IDXGISwapChain3> swap_;
    ComPtr<ID3D12RootSignature> root_,rayRoot_;
    ComPtr<ID3D12Device5> rayDevice_;
    ComPtr<ID3D12GraphicsCommandList4> rayList_;
    D3D12_GPU_VIRTUAL_ADDRESS rayAddress_{};
    bool usingRays_{};
    ComPtr<ID3D12GraphicsCommandList> cmd_,copy_;
    ComPtr<ID3D12CommandAllocator> uploader_;
    Heap rtvs_,dsvs_;
    Resource depth_,sun_,local_map_,atlas_,multisample_;
    ID3D12Resource* shadow_target_{};
    bool enable_local_{},enable_atlas_{},enable_filters_{};
    Resource peel_,filters_[2];
    int writing_filter_=-1;
    bool front_ready_{};
    static constexpr UINT detail=2, hdrDetail=3, backdrop=4, defocus=5, attachmentCount=6;
    PipelinePtr clear_pipeline_,reconstruct_,defocus_;
    Attachment attachment_[attachmentCount];
    UINT postScene_=0;
    bool backdropReady_=false, sceneReady_=false;
    int offscreen_=-1;
    bool world_target_=false;
    ComPtr<ID3D12QueryHeap> queries_;
    UINT64 frequency_{},target_bytes_{};
    Profile profile_;
    bool range_open_{};
    std::shared_ptr<StreamCache> streamCache_=std::make_shared<StreamCache>();
    Frame ring_[frames];
    Event event_;
    Stats stats_;
    UINT width_{},height_{},index_{},rtv_stride_{},dsv_stride_{},srv_stride_{};
    bool reverse_depth_{};
    bool active_{},shadow_{};
#ifdef GE_GPU_TESTS
    Draw* pending_release_{};
    ComPtr<ID3D12Fence> gate_;
#endif
    D3D12_CPU_DESCRIPTOR_HANDLE rtv() const { return offset(rtvs_.Get(),multisample_?0:index_,rtv_stride_); }
    D3D12_CPU_DESCRIPTOR_HANDLE dsv(UINT i=0) const { return offset(dsvs_.Get(),i,dsv_stride_); }
    void outside_frame() const {
        if(active_) throw std::logic_error("Cannot upload or resize inside a frame");
    }
    UINT64 signal() {
        check(queue_->Signal(fence_.Get(),++stats_.submitted),"Signal",gpu_.Get());
        return stats_.submitted;
    }
    void wait(UINT64 ticket) {
        if(fence_->GetCompletedValue()<ticket){
            check(fence_->SetEventOnCompletion(ticket,event_.handle),"Fence::SetEventOnCompletion",gpu_.Get());
            if(WaitForSingleObject(event_.handle,15000)!=WAIT_OBJECT_0) {
                check(gpu_->GetDeviceRemovedReason(),"Fence timeout",gpu_.Get());
                throw std::runtime_error("GPU fence timed out after 15 s");
            }
        }
        if(fence_->GetCompletedValue()==UINT64_MAX) check(DXGI_ERROR_DEVICE_REMOVED,"Fence",gpu_.Get());
    }
    void run(ID3D12GraphicsCommandList* list) {
        check(list->Close(),"CommandList::Close",gpu_.Get());
        ID3D12CommandList* submit[]={list};
        queue_->ExecuteCommandLists(1,submit);
    }
    void begin_copy(){
        check(uploader_->Reset(),"upload allocator reset");
        check(copy_->Reset(uploader_.Get(),nullptr),"upload list reset");
    }
    void finish_copy(){
        run(copy_.Get());
        wait(signal()); // Separate startup upload batch. Staging allocations live through this fence.
    }
    Heap heap(D3D12_DESCRIPTOR_HEAP_TYPE type,UINT count,bool visible=false) {
        Heap result;
        D3D12_DESCRIPTOR_HEAP_DESC d{type,count,visible?D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE:D3D12_DESCRIPTOR_HEAP_FLAG_NONE,0};
        check(gpu_->CreateDescriptorHeap(&d,IID_PPV_ARGS(&result)),"descriptor heap",gpu_.Get());
        return result;
    }
    Resource resource(const D3D12_RESOURCE_DESC& d,State state,D3D12_HEAP_TYPE type=D3D12_HEAP_TYPE_DEFAULT,
                      const D3D12_CLEAR_VALUE* clear=nullptr) {
        D3D12_HEAP_PROPERTIES props{};
        props.Type=type; props.CreationNodeMask=props.VisibleNodeMask=1;
        Resource out;
        auto hr=gpu_->CreateCommittedResource(&props,D3D12_HEAP_FLAG_NONE,&d,state,clear,IID_PPV_ARGS(&out));
        if(hr==E_OUTOFMEMORY&&streamCache_->trim())
            hr=gpu_->CreateCommittedResource(&props,D3D12_HEAP_FLAG_NONE,&d,state,clear,IID_PPV_ARGS(&out));
        if(hr==E_OUTOFMEMORY){
            // May be called from a texture job. Frame counters belong to the render thread.
            DXGI_QUERY_VIDEO_MEMORY_INFO info{};
            adapter_->QueryVideoMemoryInfo(0,DXGI_MEMORY_SEGMENT_GROUP_LOCAL,&info);
            throw std::runtime_error(std::format("GPU memory allocation failed: {}x{}, usage={} budget={} bytes",d.Width,d.Height,info.CurrentUsage,info.Budget));
        }
        check(hr,"CreateCommittedResource",gpu_.Get());
        return out;
    }
    Resource buffer(UINT64 bytes,D3D12_HEAP_TYPE type,State state) {
        auto d=image_desc(1,1,DXGI_FORMAT_UNKNOWN);
        d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
        d.Width=bytes; d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        return resource(d,state,type);
    }
    Resource stage(const void* data,size_t stride,size_t pitch,size_t rows){
        auto upload=buffer(pitch*rows,D3D12_HEAP_TYPE_UPLOAD,D3D12_RESOURCE_STATE_GENERIC_READ);
        void* ptr{};
        D3D12_RANGE none{};
        check(upload->Map(0,&none,&ptr),"upload map",gpu_.Get());
        for(size_t i=0;i<rows;++i)
            std::memcpy(static_cast<std::byte*>(ptr)+i*pitch,static_cast<const std::byte*>(data)+i*stride,stride);
        upload->Unmap(0,nullptr);
        return upload;
    }
    Resource stream_upload(const void* data,UINT bytes){
        auto upload=streamCache_->get(bytes,StreamCache::upload);
        if(!upload)upload=buffer(StreamCache::capacity(bytes),D3D12_HEAP_TYPE_UPLOAD,D3D12_RESOURCE_STATE_GENERIC_READ);
        void* ptr{};
        D3D12_RANGE none{},written{0,bytes};
        check(upload->Map(0,&none,&ptr),"stream map",gpu_.Get());
        std::memcpy(ptr,data,bytes);
        upload->Unmap(0,&written);
        return upload;
    }
    void collect(Frame& f){
        if(f.markers.empty()) return;
        if(profile_.serial<f.ticket){
            void* data{};
            D3D12_RANGE read{0,2*f.markers.size()*sizeof(UINT64)};
            check(f.timestamps->Map(0,&read,&data),"timestamp map");
            const auto* ticks=static_cast<const UINT64*>(data);
            auto s=stats();
            Profile result{f.ticket,target_bytes_,s.usage,s.budget,{}};
            for(size_t j=0;j<f.markers.size();++j)
                result.timings.push_back({f.markers[j],1000.*double(ticks[2*j+1]-ticks[2*j])/double(frequency_)});
            D3D12_RANGE none{};
            f.timestamps->Unmap(0,&none);
            profile_=std::move(result);
        }
        f.markers.clear();
    }
    bool supports_samples(UINT n) const {
        for(auto fmt:{color_format,hdr_format,depth_format}){
            D3D12_FEATURE_DATA_MULTISAMPLE_QUALITY_LEVELS q{fmt,n,D3D12_MULTISAMPLE_QUALITY_LEVELS_FLAG_NONE,0};
            if(FAILED(gpu_->CheckFeatureSupport(D3D12_FEATURE_MULTISAMPLE_QUALITY_LEVELS,&q,sizeof(q))) || !q.NumQualityLevels)return false;
            D3D12_FEATURE_DATA_FORMAT_SUPPORT f{fmt};
            if(FAILED(gpu_->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT,&f,sizeof(f))))return false;
            if(fmt!=depth_format && !(f.Support1&D3D12_FORMAT_SUPPORT1_MULTISAMPLE_RESOLVE))return false;
        }
        return true;
    }
    // All samples share the direct queue, like the main depth buffer. The destination
    // is always single-sample, including when it is read back before Present.
    void resolve(const Resource& src,const Resource& dest,DXGI_FORMAT fmt,State before,State after){
        transition(cmd_.Get(),src.Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_RESOLVE_SOURCE);
        transition(cmd_.Get(),dest.Get(),before,D3D12_RESOURCE_STATE_RESOLVE_DEST);
        cmd_->ResolveSubresource(dest.Get(),0,src.Get(),0,fmt);
        transition(cmd_.Get(),dest.Get(),D3D12_RESOURCE_STATE_RESOLVE_DEST,after);
        transition(cmd_.Get(),src.Get(),D3D12_RESOURCE_STATE_RESOLVE_SOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);
    }
    UINT64 allocation(const Resource& resource) const {
        auto desc=resource->GetDesc();
        return gpu_->GetResourceAllocationInfo(0,1,&desc).SizeInBytes;
    }
    void targets(){
        for(UINT i=0;i<frames;++i) {
            auto& f=ring_[i];
            check(swap_->GetBuffer(i,IID_PPV_ARGS(&f.buffer)),"GetBuffer",gpu_.Get());
            if(stats_.samples==1)gpu_->CreateRenderTargetView(f.buffer.Get(),nullptr,offset(rtvs_.Get(),i,rtv_stride_));
        }
        if(stats_.samples>1){
            auto color=image_desc(width_,height_,color_format,D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
            color.SampleDesc.Count=stats_.samples;
            multisample_=resource(color,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_HEAP_TYPE_DEFAULT);
            gpu_->CreateRenderTargetView(multisample_.Get(),nullptr,rtv());
        }
        D3D12_CLEAR_VALUE clear{depth_format};
        clear.DepthStencil.Depth=reverse_depth_?0.f:1.f;
        auto desc=image_desc(width_,height_,depth_format,D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL);
        desc.SampleDesc.Count=stats_.samples;
        depth_=resource(desc,D3D12_RESOURCE_STATE_DEPTH_WRITE,D3D12_HEAP_TYPE_DEFAULT,&clear);
        gpu_->CreateDepthStencilView(depth_.Get(),nullptr,dsv());
        clear.DepthStencil.Depth=1.f;
        if(!sun_) {
            desc=image_desc(shadow_size,shadow_size,DXGI_FORMAT_R32_TYPELESS,D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL);
            sun_=resource(desc,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_HEAP_TYPE_DEFAULT,&clear);
            D3D12_DEPTH_STENCIL_VIEW_DESC sd{};
            sd.Format=depth_format; sd.ViewDimension=D3D12_DSV_DIMENSION_TEXTURE2D;
            gpu_->CreateDepthStencilView(sun_.Get(),&sd,dsv(1));
            if(enable_local_){
                local_map_=resource(desc,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_HEAP_TYPE_DEFAULT,&clear);
                gpu_->CreateDepthStencilView(local_map_.Get(),&sd,dsv(2+attachmentCount));
            }
            if(enable_atlas_){
                atlas_=resource(desc,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_HEAP_TYPE_DEFAULT,&clear);
                gpu_->CreateDepthStencilView(atlas_.Get(),&sd,dsv(3+attachmentCount));
            }
            if(enable_filters_){
                peel_=resource(desc,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_HEAP_TYPE_DEFAULT,&clear);
                gpu_->CreateDepthStencilView(peel_.Get(),&sd,dsv(4+attachmentCount));
                auto filter=image_desc(shadow_size,shadow_size,color_format,D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
                D3D12_CLEAR_VALUE white{color_format};
                for(float& v:white.Color)v=1.f;
                for(UINT i=0;i<2;++i){
                    filters_[i]=resource(filter,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_HEAP_TYPE_DEFAULT,&white);
                    gpu_->CreateRenderTargetView(filters_[i].Get(),nullptr,offset(rtvs_.Get(),frames+attachmentCount+i,rtv_stride_));
                }
            }
        }
        target_bytes_=allocation(depth_)+allocation(sun_)+frames*allocation(ring_[0].buffer);
        if(local_map_)target_bytes_+=allocation(local_map_);
        if(atlas_)target_bytes_+=allocation(atlas_);
        if(peel_)target_bytes_+=allocation(peel_)+allocation(filters_[0])+allocation(filters_[1]);
        if(multisample_)target_bytes_+=allocation(multisample_);
    }
    void bind_filters(ID3D12DescriptorHeap* table,D3D12_SHADER_RESOURCE_VIEW_DESC srv){
        gpu_->CreateShaderResourceView(peel_.Get(),&srv,offset(table,peelSlot,srv_stride_));
        srv.Format=color_format;
        gpu_->CreateShaderResourceView(filters_[0].Get(),&srv,offset(table,filterSlot,srv_stride_));
        gpu_->CreateShaderResourceView(filters_[1].Get(),&srv,offset(table,secondFilterSlot,srv_stride_));
    }
    Heap sample_table(const Attachment& a,ID3D12Resource* background=nullptr,bool perSample=false){
        auto table=heap(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,slots,true);
        for(UINT j=2;j<localSlot;++j){
            auto* src=background&&j==2?background:background&&j==3?attachment_[defocus].color.Get():a.color.Get();
            gpu_->CreateShaderResourceView(src,nullptr,offset(table.Get(),j,srv_stride_));
        }
        gpu_->CreateShaderResourceView(perSample?a.multisample.Get():a.color.Get(),nullptr,offset(table.Get(),0,srv_stride_));
        D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.Format=DXGI_FORMAT_R32_FLOAT;srv.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
        srv.Texture2D.MipLevels=1;srv.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        gpu_->CreateShaderResourceView(sun_.Get(),&srv,offset(table.Get(),1,srv_stride_));
        gpu_->CreateShaderResourceView(local_map_.Get(),&srv,offset(table.Get(),localSlot,srv_stride_));
        gpu_->CreateShaderResourceView(atlas_.Get(),&srv,offset(table.Get(),atlasSlot,srv_stride_));
        bind_filters(table.Get(),srv);
        return table;
    }
    ID3D12DescriptorHeap* composite_table(bool perSample){
        // Each input resolution has an immutable mapping. Never rewrite a
        // sampled heap while a previous frame is in flight.
        auto& a=attachment_[postScene_];
        auto& table=perSample?a.sampleComposite:a.composite;
        if(!table)table=sample_table(a,attachment_[backdrop].color.Get(),perSample);
        return table.Get();
    }
    void ensure_target(UINT i){
        if(attachment_[i].color)return;
        const auto format=i==detail?color_format:hdr_format;
        const bool doubled=i==detail || i==hdrDetail;
        if(doubled){
            if(width_>D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION/2 || height_>D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION/2)
                throw std::invalid_argument("supersampled extent exceeds device limit");
            if(i==detail && !reconstruct_)reconstruct_=pipeline(Pass::triangle,std::as_bytes(std::span(clear_vs)),
                                                    std::as_bytes(std::span(reconstruct_ps)));
        }
        Attachment a;
        const UINT scale=i==defocus?8u:(i==1 || i==backdrop)?2u:1u;
        a.w=doubled?width_*2:(width_+scale-1)/scale;
        a.h=doubled?height_*2:(height_+scale-1)/scale;
        auto color=image_desc(a.w,a.h,format,D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
        D3D12_CLEAR_VALUE black{format};black.Color[3]=1;
        if(stats_.samples>1){
            color.SampleDesc.Count=stats_.samples;
            a.multisample=resource(color,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_HEAP_TYPE_DEFAULT,&black);
            a.color=resource(image_desc(a.w,a.h,format),D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_HEAP_TYPE_DEFAULT);
        }else a.color=resource(color,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_HEAP_TYPE_DEFAULT,&black);
        gpu_->CreateRenderTargetView(a.multisample?a.multisample.Get():a.color.Get(),nullptr,offset(rtvs_.Get(),frames+i,rtv_stride_));
        a.sampled=sample_table(a);
        target_bytes_+=allocation(a.color)+(a.multisample?allocation(a.multisample):0);
        attachment_[i]=std::move(a);
    }
    void make_root(bool rays=false){
        D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,slots,0,0,0};
        D3D12_ROOT_PARAMETER p[3]{};
        p[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        p[0].Constants={0,0,60};
        p[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        p[1].DescriptorTable={1,&range}; p[1].ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
        // 60 frame constants + a descriptor table + three origin coordinates = 64 DWORDs.
        p[2].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        p[2].Constants={1,0,3};
        if(rays){
            // Inline lighting has no local-shadow b1 input. Reuse its root budget for t0,space1.
            p[2].ParameterType=D3D12_ROOT_PARAMETER_TYPE_SRV;
            p[2].Descriptor={0,1};p[2].ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
        }
        D3D12_STATIC_SAMPLER_DESC samplers[2]{};
        for(UINT i=0;i<2;++i){
            auto& s=samplers[i];
            s.Filter=i?D3D12_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT:D3D12_FILTER_MIN_MAG_MIP_LINEAR;
            s.AddressU=s.AddressV=s.AddressW=i?D3D12_TEXTURE_ADDRESS_MODE_CLAMP:D3D12_TEXTURE_ADDRESS_MODE_WRAP;
            s.ShaderRegister=i; s.ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
            s.MaxAnisotropy=1; s.MaxLOD=D3D12_FLOAT32_MAX; s.ComparisonFunc=D3D12_COMPARISON_FUNC_LESS_EQUAL;
        }
        D3D12_ROOT_SIGNATURE_DESC desc{3,p,2,samplers,D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT};
        ComPtr<ID3DBlob> blob,errors;
        auto hr=D3D12SerializeRootSignature(&desc,D3D_ROOT_SIGNATURE_VERSION_1,&blob,&errors);
        if(FAILED(hr)&&errors) throw std::runtime_error(static_cast<char*>(errors->GetBufferPointer()));
        check(hr,"serialize root signature");
        auto& signature=rays?rayRoot_:root_;
        check(gpu_->CreateRootSignature(0,blob->GetBufferPointer(),blob->GetBufferSize(),IID_PPV_ARGS(&signature)),"root signature");
    }
    void start_graphics(Frame& f) {
        check(cmd_->Reset(f.allocator.Get(),nullptr),"graphics list reset");
        usingRays_=false;
        cmd_->SetGraphicsRootSignature(root_.Get());
        cmd_->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    }
    // CPU descriptors remain valid until resize, which can only run outside a frame.
    // A command list boundary loses raster bindings, but not the attachment contents.
    struct Output {
        UINT width{},height{};
        D3D12_CPU_DESCRIPTOR_HANDLE color{},depth{};
    } output_;
    void bind_output(Output target) {
        output_=target;
        const auto width=target.width,height=target.height;
        D3D12_VIEWPORT vp{0,0,float(width),float(height),0,1};
        D3D12_RECT scissor{0,0,LONG(width),LONG(height)};
        cmd_->RSSetViewports(1,&vp); cmd_->RSSetScissorRects(1,&scissor);
        if(target.color.ptr)cmd_->OMSetRenderTargets(1,&target.color,FALSE,&target.depth);
        else cmd_->OMSetRenderTargets(0,nullptr,FALSE,&target.depth);
    }
    void bind_main() {
        bind_output({width_,height_,rtv(),dsv()});
    }
public:
    D3D(platform::Surface s,const Options& opt) : width_(s.width),height_(s.height) {
        reverse_depth_=opt.main_depth==DepthOrder::reversed;
        enable_local_=opt.local_shadow;
        enable_filters_=opt.transmission_atlas;
        enable_atlas_=opt.shadow_atlas||enable_filters_;
        if(opt.samples!=1 && opt.samples!=2 && opt.samples!=4)throw std::invalid_argument("samples must be 1, 2 or 4");
        if(!s.handle || !s.width || !s.height || !event_.handle) throw std::invalid_argument("invalid D3D12 surface/event");
        if(opt.debug) {
            ComPtr<ID3D12Debug> debug;
            check(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)),"D3D12 debug layer (Windows Graphics Tools)");
            debug->EnableDebugLayer();
            stats_.debug=true;
        }
        check(CreateDXGIFactory2(0,IID_PPV_ARGS(&factory_)),"CreateDXGIFactory2");
        for(UINT i=0;;++i){
            ComPtr<IDXGIAdapter4> candidate;
            auto hr=factory_->EnumAdapterByGpuPreference(i,DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,IID_PPV_ARGS(&candidate));
            if(hr==DXGI_ERROR_NOT_FOUND) break;
            check(hr,"EnumAdapterByGpuPreference");
            DXGI_ADAPTER_DESC3 d{};
            check(candidate->GetDesc3(&d),"GetDesc3");
            if(d.Flags&DXGI_ADAPTER_FLAG3_SOFTWARE) continue;
            auto name=narrow(d.Description);
            if(name.find(opt.adapter_filter)==std::string::npos) continue;
            if(FAILED(D3D12CreateDevice(candidate.Get(),D3D_FEATURE_LEVEL_12_0,IID_PPV_ARGS(&gpu_)))) continue;
            adapter_=candidate;
            stats_.adapter=name; stats_.dedicated=d.DedicatedVideoMemory;
            break;
        }
        if(!gpu_) throw std::runtime_error("No compatible D3D12 hardware adapter: "+opt.adapter_filter);
        for(UINT count=opt.samples;count>1;count/=2)if(supports_samples(count)){stats_.samples=count;break;}
        D3D12_FEATURE_DATA_FORMAT_SUPPORT hdr{hdr_format};
        stats_.sampleRead=stats_.samples>1 &&
            SUCCEEDED(gpu_->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT,&hdr,sizeof(hdr))) &&
            (hdr.Support1&D3D12_FORMAT_SUPPORT1_MULTISAMPLE_LOAD)!=0;
        if(opt.debug) check(gpu_.As(&messages_),"D3D12 info queue");
        D3D12_COMMAND_QUEUE_DESC q{};
        check(gpu_->CreateCommandQueue(&q,IID_PPV_ARGS(&queue_)),"direct queue");
        check(gpu_->CreateCommandQueue(&q,IID_PPV_ARGS(&texture_queue_)),"texture queue");
        check(queue_->GetTimestampFrequency(&frequency_),"GetTimestampFrequency");
        D3D12_QUERY_HEAP_DESC queries{D3D12_QUERY_HEAP_TYPE_TIMESTAMP,2*ranges*frames,0};
        check(gpu_->CreateQueryHeap(&queries,IID_PPV_ARGS(&queries_)),"timestamp heap");
        for(auto& f:ring_) f.timestamps=buffer(2*ranges*sizeof(UINT64),D3D12_HEAP_TYPE_READBACK,D3D12_RESOURCE_STATE_COPY_DEST);
        check(gpu_->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence_)),"fence");
        for(auto& f:ring_) check(gpu_->CreateCommandAllocator(q.Type,IID_PPV_ARGS(&f.allocator)),"allocator");
        check(gpu_->CreateCommandAllocator(q.Type,IID_PPV_ARGS(&uploader_)),"upload allocator");
        check(gpu_->CreateCommandList(0,q.Type,ring_[0].allocator.Get(),nullptr,IID_PPV_ARGS(&cmd_)),"graphics list");
        check(gpu_->CreateCommandList(0,q.Type,uploader_.Get(),nullptr,IID_PPV_ARGS(&copy_)),"upload list");
        check(cmd_->Close(),"initialize graphics list");
        check(copy_->Close(),"initialize upload list");
        DXGI_SWAP_CHAIN_DESC1 sc{};
        sc.Width=s.width; sc.Height=s.height; sc.Format=color_format;
        sc.SampleDesc.Count=1; sc.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sc.BufferCount=frames; sc.SwapEffect=DXGI_SWAP_EFFECT_FLIP_DISCARD;
        auto hwnd=static_cast<HWND>(s.handle);
        ComPtr<IDXGISwapChain1> first;
        check(factory_->CreateSwapChainForHwnd(queue_.Get(),hwnd,&sc,nullptr,nullptr,&first),"CreateSwapChainForHwnd");
        check(factory_->MakeWindowAssociation(hwnd,DXGI_MWA_NO_ALT_ENTER),"window association");
        check(first.As(&swap_),"IDXGISwapChain3");
        rtvs_=heap(D3D12_DESCRIPTOR_HEAP_TYPE_RTV,frames+attachmentCount+2);
        dsvs_=heap(D3D12_DESCRIPTOR_HEAP_TYPE_DSV,7+attachmentCount);
        rtv_stride_=gpu_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        dsv_stride_=gpu_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
        srv_stride_=gpu_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        targets(); make_root();
        D3D12_FEATURE_DATA_D3D12_OPTIONS5 dxr{};
        D3D12_FEATURE_DATA_SHADER_MODEL sm{D3D_SHADER_MODEL_6_5};
        stats_.inlineRays=SUCCEEDED(gpu_->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5,&dxr,sizeof(dxr)))&&
            dxr.RaytracingTier>=D3D12_RAYTRACING_TIER_1_1&&
            SUCCEEDED(gpu_->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL,&sm,sizeof(sm)))&&
            sm.HighestShaderModel>=D3D_SHADER_MODEL_6_5&&SUCCEEDED(gpu_.As(&rayDevice_))&&SUCCEEDED(cmd_.As(&rayList_));
        if(stats_.inlineRays)make_root(true);
        if(multisample_)clear_pipeline_=pipeline(Pass::triangle,std::as_bytes(std::span(clear_vs)),std::as_bytes(std::span(clear_ps)));
    }
    ~D3D() override {
        try { if(queue_ && fence_) wait(signal()); } catch(...) {}
    }
    Stats stats() const override {
        auto s=stats_;
        DXGI_QUERY_VIDEO_MEMORY_INFO info{};
        check(adapter_->QueryVideoMemoryInfo(0,DXGI_MEMORY_SEGMENT_GROUP_LOCAL,&info),"QueryVideoMemoryInfo");
        s.budget=info.Budget; s.usage=info.CurrentUsage;
        s.completed=fence_->GetCompletedValue();
        return s;
    }
    void resize(unsigned w,unsigned h) override {
        outside_frame();
        if(!w || !h || (w==width_ && h==height_)) return;
        idle();
        for(auto& f:ring_) f.buffer.Reset();
        depth_.Reset();
        multisample_.Reset();
        for(auto& a:attachment_) a={};
        postScene_=0;
        check(swap_->ResizeBuffers(frames,w,h,color_format,0),"ResizeBuffers",gpu_.Get());
        width_=w; height_=h;
        targets();
    }
    PipelinePtr pipeline(Pass pass,Bytes vs,Bytes ps,VertexLayout layout=VertexLayout::mesh) override {
        if(pass==Pass::sample_composite && !stats_.sampleRead)
            throw std::logic_error("sample composite requires multisample HDR loads");
        validate_dxil(vs,"vertex shader");
        const bool shadow=is_shadow(pass);
        const bool worldPass=pass==Pass::world||pass==Pass::ray_world||pass==Pass::world_additive;
        const bool additive=pass==Pass::additive||pass==Pass::scene_additive||pass==Pass::world_additive;
        const bool rayPass=pass==Pass::ray_solid||pass==Pass::ray_opaque||pass==Pass::ray_world;
        bool indexed=shadow || additive || rayPass || worldPass || pass==Pass::solid || pass==Pass::lines ||
            pass==Pass::opaque || pass==Pass::silhouette || pass==Pass::water;
        if(pass!=Pass::shadow) validate_dxil(ps,"pixel shader");
        auto pipe=std::make_shared<NativePipeline>();
        pipe->pass=pass;
        pipe->instanced=layout==VertexLayout::instanced;
        if(!pipe->instanced && layout!=VertexLayout::mesh)throw std::invalid_argument("Invalid vertex layout");
        if(pipe->instanced && !indexed)throw std::invalid_argument("Instancing requires indexed geometry");
        D3D12_INPUT_ELEMENT_DESC input[]={
            {"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,0,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
            {"NORMAL",0,DXGI_FORMAT_R32G32B32_FLOAT,0,12,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
            {"COLOR",0,DXGI_FORMAT_R32G32B32A32_FLOAT,0,24,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
            {"TEXCOORD",0,DXGI_FORMAT_R32G32_FLOAT,0,40,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
            {"INSTANCE",0,DXGI_FORMAT_R32G32B32A32_FLOAT,1,0,D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA,1},
            {"INSTANCE",1,DXGI_FORMAT_R32G32B32A32_FLOAT,1,16,D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA,1},
            {"INSTANCE",2,DXGI_FORMAT_R32G32B32A32_FLOAT,1,32,D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA,1},
            {"INSTANCE",3,DXGI_FORMAT_R32G32B32A32_FLOAT,1,48,D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA,1}
        };
        D3D12_GRAPHICS_PIPELINE_STATE_DESC d{};
        if(rayPass&&!rayRoot_)throw std::logic_error("inline ray queries unavailable");
        d.pRootSignature=rayPass?rayRoot_.Get():root_.Get(); d.VS={vs.data(),vs.size()};
        if(pass!=Pass::shadow) d.PS={ps.data(),ps.size()};
        if(indexed) d.InputLayout={input,pipe->instanced?8u:pass==Pass::shadow?1u:4u};
        auto& b=d.BlendState.RenderTarget[0];
        b.SrcBlend=b.SrcBlendAlpha=D3D12_BLEND_ONE;
        b.DestBlend=b.DestBlendAlpha=D3D12_BLEND_ZERO;
        b.BlendOp=b.BlendOpAlpha=D3D12_BLEND_OP_ADD;
        b.LogicOp=D3D12_LOGIC_OP_NOOP;
        b.RenderTargetWriteMask=D3D12_COLOR_WRITE_ENABLE_ALL;
        if(additive){
            b.BlendEnable=TRUE;b.SrcBlend=D3D12_BLEND_SRC_ALPHA;b.DestBlend=D3D12_BLEND_ONE;
            b.RenderTargetWriteMask=D3D12_COLOR_WRITE_ENABLE_RED|D3D12_COLOR_WRITE_ENABLE_GREEN|D3D12_COLOR_WRITE_ENABLE_BLUE;
        }else if(pass==Pass::water){
            b.BlendEnable=TRUE;b.SrcBlend=D3D12_BLEND_SRC_ALPHA;b.DestBlend=D3D12_BLEND_INV_SRC_ALPHA;
        }
        d.SampleMask=UINT_MAX; d.SampleDesc.Count=shadow?1:stats_.samples;
        d.RasterizerState.MultisampleEnable=d.SampleDesc.Count>1;
        d.RasterizerState.FillMode=pass==Pass::lines?D3D12_FILL_MODE_WIREFRAME:D3D12_FILL_MODE_SOLID;
        d.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;
        d.RasterizerState.DepthClipEnable=TRUE;
        if(shadow) { d.RasterizerState.DepthBias=250; d.RasterizerState.SlopeScaledDepthBias=1.5f; }
        // The outline kernel translates the cutout by at most 2.25 output
        // pixels on one axis. On the 2x HDR target allow 4.5 depth slopes
        // plus raster subpixel error. A constant bias fails on edge-on cards.
        if(pass==Pass::silhouette)d.RasterizerState.SlopeScaledDepthBias=4.75f;
        d.DepthStencilState.DepthEnable=indexed && pass!=Pass::lines;
        d.DepthStencilState.DepthWriteMask=d.DepthStencilState.DepthEnable && !additive && pass!=Pass::water?
            D3D12_DEPTH_WRITE_MASK_ALL:D3D12_DEPTH_WRITE_MASK_ZERO;
        d.DepthStencilState.DepthFunc=(worldPass||pass==Pass::additive||pass==Pass::solid||pass==Pass::ray_solid) && reverse_depth_?
            D3D12_COMPARISON_FUNC_GREATER_EQUAL:D3D12_COMPARISON_FUNC_LESS_EQUAL;
        d.DSVFormat=depth_format;
        d.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        if(!shadow || pass==Pass::filtered_shadow) {
            d.NumRenderTargets=1;
            d.RTVFormats[0]=(worldPass || pass==Pass::scene_additive || pass==Pass::opaque || pass==Pass::ray_opaque || pass==Pass::silhouette || pass==Pass::sky || pass==Pass::water)?hdr_format:color_format;
        }
        auto hr=gpu_->CreateGraphicsPipelineState(&d,IID_PPV_ARGS(&pipe->state));
        if(FAILED(hr)) verify();
        check(hr,"GraphicsPipelineState (shader/root signature)",gpu_.Get());
        return pipe;
    }
    InstancePtr instances(std::span<const Instance> rows) override {
        outside_frame();
        if(rows.empty() || rows.size_bytes()>UINT_MAX)throw std::invalid_argument("Invalid instance buffer size");
        auto obj=std::make_shared<NativeInstances>();
        const auto bytes=UINT(rows.size_bytes());
        obj->data=buffer(bytes,D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_COMMON);
        auto upload=stage(rows.data(),bytes,bytes,1);
        begin_copy();
        copy_->CopyBufferRegion(obj->data.Get(),0,upload.Get(),0,bytes);
        transition(copy_.Get(),obj->data.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);
        finish_copy();
        obj->vb={obj->data->GetGPUVirtualAddress(),bytes,sizeof(Instance)};
        obj->count=UINT(rows.size());
        return obj;
    }
    MeshPtr mesh(std::span<const Vertex> vertices,std::span<const std::uint32_t> indices) override {
        outside_frame();
        if(vertices.empty() || indices.empty() || indices.size()%3 || vertices.size_bytes()>UINT_MAX ||
           indices.size_bytes()>UINT_MAX || std::ranges::max(indices)>=vertices.size())
            throw std::invalid_argument("Invalid indexed geometry");
        auto obj=std::make_shared<NativeMesh>();
        const UINT v=UINT(vertices.size_bytes()), i=UINT(indices.size_bytes());
        // Buffers are promoted from COMMON to COPY_DEST on first copy.
        obj->vertices=buffer(v,D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_COMMON);
        obj->indices=buffer(i,D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_COMMON);
        auto vb=stage(vertices.data(),v,v,1),ib=stage(indices.data(),i,i,1);
        begin_copy();
        copy_->CopyBufferRegion(obj->vertices.Get(),0,vb.Get(),0,v);
        copy_->CopyBufferRegion(obj->indices.Get(),0,ib.Get(),0,i);
        transition(copy_.Get(),obj->vertices.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER|D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        transition(copy_.Get(),obj->indices.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_INDEX_BUFFER|D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        finish_copy();
        obj->vb={obj->vertices->GetGPUVirtualAddress(),v,sizeof(Vertex)};
        obj->ib={obj->indices->GetGPUVirtualAddress(),i,DXGI_FORMAT_R32_UINT};
        obj->count=UINT(indices.size());
        return obj;
    }
    MeshPtr stream(std::span<const Vertex> vertices,std::span<const std::uint32_t> indices) override {
        outside_frame();
        if(vertices.empty() || indices.empty() || indices.size()%3 || vertices.size_bytes()>UINT_MAX ||
           indices.size_bytes()>UINT_MAX || std::ranges::max(indices)>=vertices.size())
            throw std::invalid_argument("Invalid dynamic geometry");
        // Per-submission upload buffers stay alive in each referencing frame's fence list.
        auto m=std::make_shared<NativeMesh>();
        UINT v=UINT(vertices.size_bytes()),i=UINT(indices.size_bytes());
        m->cache=streamCache_;
        m->vertices=stream_upload(vertices.data(),v);m->indices=stream_upload(indices.data(),i);
        m->vb={m->vertices->GetGPUVirtualAddress(),v,sizeof(Vertex)};
        m->ib={m->indices->GetGPUVirtualAddress(),i,DXGI_FORMAT_R32_UINT};
        m->count=UINT(indices.size());return m;
    }
    TexturePtr texture(const Image& image) override {
        outside_frame();
        if(!image.width || !image.height || image.width>16384 || image.height>16384 ||
            image.rgba.size()!=size_t(image.width)*image.height*4)
            throw std::invalid_argument("Invalid RGBA8 texture size");
        return upload_image(image.width,image.height,color_format,image.rgba.data(),image.width*4,image.height);
    }
    std::vector<TexturePtr> upload_rgba(std::span<const Image> images) override {
        if(images.empty())return {};
        for(const auto& image:images)
            if(!image.width||!image.height||image.width>16384||image.height>16384||
               image.rgba.size()!=std::size_t(image.width)*image.height*4)
                throw std::invalid_argument("Invalid RGBA8 texture size");
        // Private recording state and completion signal per caller. Neither
        // the frame ring nor the synchronous uploader is touched here.
        ComPtr<ID3D12CommandAllocator> pool;
        ComPtr<ID3D12GraphicsCommandList> list;
        ComPtr<ID3D12Fence> done;
        check(gpu_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&pool)),"texture allocator");
        check(gpu_->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,pool.Get(),nullptr,IID_PPV_ARGS(&list)),"texture list");
        check(gpu_->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&done)),"texture fence");
        std::vector<Resource> staging;
        std::vector<TexturePtr> ready;
        staging.reserve(images.size());ready.reserve(images.size());
        for(const auto& image:images){
            auto obj=std::make_shared<NativeTexture>();
            auto desc=image_desc(image.width,image.height,color_format);
            obj->image=resource(desc,D3D12_RESOURCE_STATE_COPY_DEST);
            D3D12_TEXTURE_COPY_LOCATION src{},dst{};
            src.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            gpu_->GetCopyableFootprints(&desc,0,1,0,&src.PlacedFootprint,nullptr,nullptr,nullptr);
            staging.push_back(stage(image.rgba.data(),image.width*4,src.PlacedFootprint.Footprint.RowPitch,image.height));
            src.pResource=staging.back().Get();dst.pResource=obj->image.Get();
            list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
            transition(list.Get(),obj->image.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            ready.push_back(bind_maps(obj));
        }
        check(list->Close(),"texture batch close",gpu_.Get());
        ID3D12CommandList* submit[]={list.Get()};
        texture_queue_->ExecuteCommandLists(1,submit);
        check(texture_queue_->Signal(done.Get(),1),"texture batch signal",gpu_.Get());
        // A null event waits on this worker. Staging outlives every submitted copy.
        check(done->SetEventOnCompletion(1,nullptr),"texture batch completion",gpu_.Get());
        if(done->GetCompletedValue()!=1)check(DXGI_ERROR_DEVICE_REMOVED,"texture batch",gpu_.Get());
        return ready;
    }
    TexturePtr texture_bc7(unsigned w,unsigned h,Bytes blocks) override {
        return compressed(w,h,BlockFormat::bc7,1,blocks);
    }
    TexturePtr compressed(unsigned w,unsigned h,BlockFormat kind,unsigned levels,Bytes blocks) override {
        outside_frame();
        if(!w || !h || w>16384 || h>16384 || w%4 || h%4 || levels<1 ||
           levels>unsigned(std::bit_width(std::max(w,h))))throw std::invalid_argument("Invalid block texture size or levels");
        DXGI_FORMAT format{};
        switch(kind){
            case BlockFormat::bc1:format=DXGI_FORMAT_BC1_UNORM;break;
            case BlockFormat::bc4:format=DXGI_FORMAT_BC4_UNORM;break;
            case BlockFormat::bc5:format=DXGI_FORMAT_BC5_UNORM;break;
            case BlockFormat::bc7:format=DXGI_FORMAT_BC7_UNORM;break;
            default:throw std::invalid_argument("Invalid block format");
        }
        auto desc=image_desc(w,h,format);
        desc.MipLevels=UINT16(levels);
        std::array<D3D12_PLACED_SUBRESOURCE_FOOTPRINT,15> layouts{};
        std::array<UINT,15> rows{};
        std::array<UINT64,15> bytes{};
        UINT64 size=0,needed=0;
        gpu_->GetCopyableFootprints(&desc,0,levels,0,layouts.data(),rows.data(),bytes.data(),&size);
        for(UINT i=0;i<levels;++i)needed+=bytes[i]*rows[i];
        if(blocks.size()!=needed)throw std::invalid_argument("Invalid block texture byte count");
        auto obj=std::make_shared<NativeTexture>();
        obj->image=resource(desc,D3D12_RESOURCE_STATE_COPY_DEST);
        auto upload=buffer(size,D3D12_HEAP_TYPE_UPLOAD,D3D12_RESOURCE_STATE_GENERIC_READ);
        D3D12_RANGE none{};void* mapped{};
        check(upload->Map(0,&none,&mapped),"compressed upload map",gpu_.Get());
        auto src=blocks.data();
        for(UINT i=0;i<levels;++i){
            auto dst=static_cast<std::byte*>(mapped)+layouts[i].Offset;
            for(UINT j=0;j<rows[i];++j){
                std::memcpy(dst+UINT64(j)*layouts[i].Footprint.RowPitch,src,bytes[i]);src+=bytes[i];
            }
        }
        upload->Unmap(0,nullptr);begin_copy();
        for(UINT i=0;i<levels;++i){
            D3D12_TEXTURE_COPY_LOCATION from{},to{};
            from.pResource=upload.Get();from.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            from.PlacedFootprint=layouts[i];
            to.pResource=obj->image.Get();to.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;to.SubresourceIndex=i;
            copy_->CopyTextureRegion(&to,0,0,0,&from,nullptr);
        }
        transition(copy_.Get(),obj->image.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        finish_copy();return bind_maps(obj);
    }
    TexturePtr material(const TexturePtr& base,const TextureLayers& layers) override{
        outside_frame();
        auto obj=std::make_shared<NativeTexture>();
        auto unwrap=[&](const TexturePtr& ptr){
            auto* t=dynamic_cast<NativeTexture*>(ptr.get());
            ComPtr<ID3D12Device> owner;
            if(!t || FAILED(t->image->GetDevice(IID_PPV_ARGS(&owner))) || owner.Get()!=gpu_.Get())
                throw std::invalid_argument("Invalid material texture");
            return t->image;
        };
        obj->image=unwrap(base);
        for(size_t i=0;i<layers.size();++i)if(layers[i])obj->layers[i]=unwrap(layers[i]);
        return bind_maps(obj);
    }
    TexturePtr upload_image(unsigned w,unsigned h,DXGI_FORMAT format,const void* data,UINT stride,UINT rows) {
        auto obj=std::make_shared<NativeTexture>();
        const auto desc=image_desc(w,h,format);
        obj->image=resource(desc,D3D12_RESOURCE_STATE_COPY_DEST);
        D3D12_TEXTURE_COPY_LOCATION src{},dst{};
        src.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        gpu_->GetCopyableFootprints(&desc,0,1,0,&src.PlacedFootprint,nullptr,nullptr,nullptr);
        auto upload=stage(data,stride,src.PlacedFootprint.Footprint.RowPitch,rows);
        src.pResource=upload.Get(); dst.pResource=obj->image.Get();
        begin_copy();
        copy_->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
        transition(copy_.Get(),obj->image.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        finish_copy();
        return bind_maps(obj);
    }
    TexturePtr bind_maps(std::shared_ptr<NativeTexture> obj){
        // A depth-writing shader may sample the material mask, never the
        // active attachment. Only a peel table exposes the completed front depth.
        const UINT tables=enable_filters_?3u:2u;
        obj->descriptors=heap(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,slots*tables,true);
        for(UINT i=2;i<localSlot;++i){
            auto* texture=obj->layers[i-2]?obj->layers[i-2].Get():obj->image.Get();
            gpu_->CreateShaderResourceView(texture,nullptr,offset(obj->descriptors.Get(),i,srv_stride_));
        }
        gpu_->CreateShaderResourceView(obj->image.Get(),nullptr,offset(obj->descriptors.Get(),0,srv_stride_));
        D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.Format=DXGI_FORMAT_R32_FLOAT; srv.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
        srv.Texture2D.MipLevels=1; srv.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        gpu_->CreateShaderResourceView(sun_.Get(),&srv,offset(obj->descriptors.Get(),1,srv_stride_));
        gpu_->CreateShaderResourceView(local_map_.Get(),&srv,offset(obj->descriptors.Get(),localSlot,srv_stride_));
        gpu_->CreateShaderResourceView(atlas_.Get(),&srv,offset(obj->descriptors.Get(),atlasSlot,srv_stride_));
        bind_filters(obj->descriptors.Get(),srv);
        for(UINT t=1;t<tables;++t){
            gpu_->CreateShaderResourceView(obj->image.Get(),nullptr,offset(obj->descriptors.Get(),t*slots,srv_stride_));
            for(UINT i=1;i<slots;++i){
                auto* depth=t==2 && i==atlasSlot?atlas_.Get():nullptr;
                gpu_->CreateShaderResourceView(depth,&srv,offset(obj->descriptors.Get(),t*slots+i,srv_stride_));
            }
        }
        return obj;
    }
    #include "RayScene.inl"
    void begin(std::array<float,4> clear) override {
        outside_frame();
        index_=swap_->GetCurrentBackBufferIndex();
        auto& f=ring_[index_];
        wait(f.ticket);
        collect(f);
        f.retained.clear();f.rayRetired.clear();rayAddress_=0;
        check(f.allocator->Reset(),"graphics allocator reset");
        start_graphics(f);
        if(!multisample_)transition(cmd_.Get(),f.buffer.Get(),D3D12_RESOURCE_STATE_PRESENT,D3D12_RESOURCE_STATE_RENDER_TARGET);
        bind_main();
        cmd_->ClearDepthStencilView(dsv(),D3D12_CLEAR_FLAG_DEPTH,reverse_depth_?0.f:1.f,0,0,nullptr);
        front_ready_=false;
        backdropReady_=sceneReady_=false;
        active_=true;
        if(multisample_){
            Draw fill{clear_pipeline_};
            std::copy(clear.begin(),clear.end(),fill.params.begin());
            draw(fill);
        }else cmd_->ClearRenderTargetView(rtv(),clear.data(),0,nullptr);
    }
    const Profile& last_profile() const override{return profile_;}
    void begin_range(std::string_view name) override {
        auto& f=ring_[index_];
        if(!active_ || range_open_ || f.markers.size()>=ranges) throw std::logic_error("invalid GPU range");
        UINT slot=2*(index_*ranges+UINT(f.markers.size()));
        f.markers.emplace_back(name);
        cmd_->EndQuery(queries_.Get(),D3D12_QUERY_TYPE_TIMESTAMP,slot);
        range_open_=true;
    }
    void end_range() override {
        if(!range_open_) throw std::logic_error("missing GPU range");
        UINT slot=2*(index_*ranges+UINT(ring_[index_].markers.size()))-1;
        cmd_->EndQuery(queries_.Get(),D3D12_QUERY_TYPE_TIMESTAMP,slot);
        range_open_=false;
    }
    void begin_target(Target target) override {
        if(!active_ || shadow_ || offscreen_>=0) throw std::logic_error("unexpected HDR pass");
        const auto index=target==Target::supersampled?detail:(target==Target::scene2x||target==Target::world2x)?hdrDetail:
                         target==Target::reflection?1u:target==Target::backdrop?backdrop:0u;
        if(index==backdrop){
            if(!defocus_)defocus_=pipeline(Pass::sky,std::as_bytes(std::span(clear_vs)),std::as_bytes(std::span(defocus_ps)));
            ensure_target(defocus);
        }
        bind_target(index,target==Target::world||target==Target::world2x);
    }
    void bind_target(UINT index,bool world=false){
        ensure_target(index);
        offscreen_=int(index);
        world_target_=world;
        auto& a=attachment_[offscreen_];
        if(!a.multisample)transition(cmd_.Get(),a.color.Get(),D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);
        auto color=offset(rtvs_.Get(),frames+offscreen_,rtv_stride_);
        // Keep HDR colour shared. Allocate depth only on first use of a given
        // convention, with an immutable descriptor and matching fast-clear value.
        const bool extra=world&&reverse_depth_;
        auto& z=extra?a.worldZ:a.z;
        auto depth=dsv(extra?5+attachmentCount+UINT(index==hdrDetail):2+index);
        D3D12_CLEAR_VALUE clear{depth_format};
        clear.DepthStencil.Depth=(index==detail||world)&&reverse_depth_?0.f:1.f;
        if(!z){
            auto desc=image_desc(a.w,a.h,depth_format,D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL);
            desc.SampleDesc.Count=stats_.samples;
            z=resource(desc,D3D12_RESOURCE_STATE_DEPTH_WRITE,D3D12_HEAP_TYPE_DEFAULT,&clear);
            gpu_->CreateDepthStencilView(z.Get(),nullptr,depth);
            target_bytes_+=allocation(z);
        }
        bind_output({a.w,a.h,color,depth});
        const float black[]={0,0,0,1};
        cmd_->ClearRenderTargetView(color,black,0,nullptr);
        cmd_->ClearDepthStencilView(depth,D3D12_CLEAR_FLAG_DEPTH,clear.DepthStencil.Depth,0,0,nullptr);
    }
    void bind_graphics_root(bool rays){
        if(rays==usingRays_)return;
        cmd_->SetGraphicsRootSignature(rays?rayRoot_.Get():root_.Get());
        usingRays_=rays;
    }
    void bind_triangle_input(ID3D12DescriptorHeap* table){
        // Changing the graphics root signature invalidates its descriptor tables.
        // A fullscreen resolve can directly follow the last inline-ray draw.
        bind_graphics_root(false);
        cmd_->SetDescriptorHeaps(1,&table);
        cmd_->SetGraphicsRootDescriptorTable(1,table->GetGPUDescriptorHandleForHeapStart());
    }
    void end_target() override {
        if(offscreen_<0) throw std::logic_error("missing HDR pass");
        const bool reduce=offscreen_==int(backdrop);
        resolve_target();
        if(reduce){
            bind_target(defocus);
            bind_triangle_input(attachment_[backdrop].sampled.Get());
            Draw blur{defocus_};
            blur.params[0]=1.f/attachment_[defocus].w;
            blur.params[1]=1.f/attachment_[defocus].h;
            draw(blur);
            resolve_target();
            backdropReady_=true;
        }
    }
    void resolve_target(){
        auto& a=attachment_[offscreen_];
        const bool reconstruct=offscreen_==int(detail);
        if(a.multisample)resolve(a.multisample,a.color,reconstruct?color_format:hdr_format,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        else transition(cmd_.Get(),a.color.Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        if(offscreen_==0 || offscreen_==int(hdrDetail)){
            postScene_=UINT(offscreen_);
            sceneReady_=true;
        }
        offscreen_=-1;
        world_target_=false;
        bind_main();
        if(reconstruct){
            bind_triangle_input(a.sampled.Get());
            draw(Draw{reconstruct_});
        }
    }
    void begin_shadow(ShadowLayer layer) override {
        if(!active_ || shadow_ || offscreen_>=0) throw std::logic_error("Unexpected shadow pass");
        if(front_ready_&&layer!=ShadowLayer::filter_back)
            throw std::logic_error("Missing rear filter pass");
        UINT index=1;
        switch(layer){
        case ShadowLayer::sun:   shadow_target_=sun_.Get();break;
        case ShadowLayer::local: index=2+attachmentCount;shadow_target_=local_map_.Get();break;
        case ShadowLayer::atlas: index=3+attachmentCount;shadow_target_=atlas_.Get();front_ready_=false;break;
        case ShadowLayer::filter_front:
        case ShadowLayer::filter_back:
            if(!enable_filters_)throw std::logic_error("Transmission atlas disabled");
            if(layer==ShadowLayer::filter_back&&!front_ready_)
                throw std::logic_error("Peeling requires a completed front layer in this frame");
            writing_filter_=layer==ShadowLayer::filter_front?0:1;
            index=3+attachmentCount+UINT(writing_filter_);
            shadow_target_=writing_filter_?peel_.Get():atlas_.Get();
            front_ready_=false;
            break;
        default: throw std::invalid_argument("Unknown shadow layer");
        }
        if(!shadow_target_)throw std::logic_error("Requested shadow map disabled");
        transition(cmd_.Get(),shadow_target_,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_DEPTH_WRITE);
        auto target=dsv(index);
        if(writing_filter_>=0){
            auto* filter=filters_[writing_filter_].Get();
            transition(cmd_.Get(),filter,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);
            const auto rt=offset(rtvs_.Get(),frames+attachmentCount+UINT(writing_filter_),rtv_stride_);
            bind_output({shadow_size,shadow_size,rt,target});
            const float white[]={1.f,1.f,1.f,1.f};
            cmd_->ClearRenderTargetView(rt,white,0,nullptr);
        }else bind_output({shadow_size,shadow_size,{},target});
        cmd_->ClearDepthStencilView(target,D3D12_CLEAR_FLAG_DEPTH,1,0,0,nullptr);
        shadow_=true;
    }
    void end_shadow() override {
        if(!shadow_) throw std::logic_error("Missing shadow pass");
        transition(cmd_.Get(),shadow_target_,D3D12_RESOURCE_STATE_DEPTH_WRITE,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        if(writing_filter_>=0){
            transition(cmd_.Get(),filters_[writing_filter_].Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            front_ready_=writing_filter_==0;
            writing_filter_=-1;
        }
        shadow_target_=nullptr;
        shadow_=false;
        bind_main();
    }
    void draw(const Draw& call) override {
        auto* p=dynamic_cast<NativePipeline*>(call.pipeline.get());
        if(front_ready_)throw std::logic_error("Missing rear filter pass");
        if(!active_ || !p || is_shadow(p->pass)!=shadow_ ||
           (p->pass==Pass::filtered_shadow)!=(writing_filter_>=0))
            throw std::logic_error("Invalid pass");
        auto* batch=dynamic_cast<NativeInstances*>(call.instances.get());
        if(p->instanced){
            if(!batch || !call.instance_count || call.first_instance>=batch->count ||
               call.instance_count>batch->count-call.first_instance)
                throw std::invalid_argument("Invalid instance range");
        }else if(call.instances || call.first_instance || call.instance_count){
            throw std::invalid_argument("Unexpected instance data");
        }
        const bool perSample=p->pass==Pass::sample_composite;
        const bool composite=perSample || p->pass==Pass::composite;
        if(composite && (offscreen_>=0 || !sceneReady_ || !backdropReady_))
            throw std::logic_error("composite requires completed scene and backdrop in this frame");
        const bool worldPass=p->pass==Pass::world||p->pass==Pass::ray_world||p->pass==Pass::world_additive;
        if(p->pass==Pass::additive && offscreen_!=-1 && offscreen_!=int(detail))
            throw std::logic_error("additive requires main or supersampled target");
        if(p->pass==Pass::scene_additive && offscreen_!=0 && offscreen_!=int(hdrDetail))
            throw std::logic_error("scene additive requires scene target");
        if(worldPass!=world_target_)
            throw std::logic_error("world draw requires a matching world target");
        if(offscreen_==int(backdrop) && p->pass!=Pass::sky && p->pass!=Pass::opaque)
            throw std::logic_error("incompatible backdrop pass");
        if(offscreen_==int(detail) && p->pass!=Pass::additive && p->pass!=Pass::solid && p->pass!=Pass::ray_solid && p->pass!=Pass::lines && p->pass!=Pass::triangle)
            throw std::logic_error("incompatible supersampled pass");
        if(p->pass==Pass::silhouette && offscreen_!=0 && offscreen_!=int(hdrDetail))
            throw std::logic_error("silhouette requires HDR scene");
        if(!worldPass && offscreen_==int(hdrDetail) && p->pass!=Pass::scene_additive && p->pass!=Pass::sky && p->pass!=Pass::opaque && p->pass!=Pass::ray_opaque && p->pass!=Pass::silhouette)
            throw std::logic_error("incompatible scene2x pass");
        auto& hold=ring_[index_].retained;
        hold.push_back(call.pipeline);
        const bool rays=p->pass==Pass::ray_solid||p->pass==Pass::ray_opaque||p->pass==Pass::ray_world;
        if(rays&&!rayAddress_)throw std::logic_error("no ray scene for this frame");
        bind_graphics_root(rays);
        cmd_->SetPipelineState(p->state.Get());
        cmd_->SetGraphicsRoot32BitConstants(0,60,call.params.data(),0);
        if(rays)cmd_->SetGraphicsRootShaderResourceView(2,rayAddress_);
        else cmd_->SetGraphicsRoot32BitConstants(2,3,call.local_origin.data(),0);
        if(p->pass==Pass::water || p->pass==Pass::post || composite){
            if(offscreen_!=(p->pass==Pass::water?0:-1)) throw std::logic_error("invalid sampled attachment");
            auto* table=composite?composite_table(perSample):attachment_[p->pass==Pass::water?1:postScene_].sampled.Get();
            if(!table)throw std::logic_error("attachment has not been rendered");
            cmd_->SetDescriptorHeaps(1,&table);
            cmd_->SetGraphicsRootDescriptorTable(1,table->GetGPUDescriptorHandleForHeapStart());
        }
        if(p->pass==Pass::triangle || p->pass==Pass::sky || p->pass==Pass::post || composite) {
            // ResolveSubresource leaves the source intact in render-target state.
            // Restore it even if the next command begins another scene in this frame.
            auto* ms=attachment_[postScene_].multisample.Get();
            if(perSample)transition(cmd_.Get(),ms,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            cmd_->DrawInstanced(3,1,0,0);
            if(perSample)transition(cmd_.Get(),ms,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);
            return;
        }
        auto* m=dynamic_cast<NativeMesh*>(call.mesh.get());
        if(!m) throw std::logic_error("Missing mesh");
        hold.push_back(call.mesh);
        if(p->pass!=Pass::shadow && p->pass!=Pass::water){
            auto* t=dynamic_cast<NativeTexture*>(call.texture.get());
            if(!t) throw std::logic_error("Missing albedo texture");
            hold.push_back(call.texture);
            auto* descriptors=t->descriptors.Get();
            cmd_->SetDescriptorHeaps(1,&descriptors);
            auto first=descriptors->GetGPUDescriptorHandleForHeapStart();
            if(shadow_)first.ptr+=UINT64(slots)*(writing_filter_==1?2:1)*srv_stride_;
            cmd_->SetGraphicsRootDescriptorTable(1,first);
        }
        if(batch){
            hold.push_back(call.instances);
            cmd_->IASetVertexBuffers(1,1,&batch->vb);
        }
        cmd_->IASetVertexBuffers(0,1,&m->vb);
        cmd_->IASetIndexBuffer(&m->ib);
        if(call.first_index>=m->count || call.first_index%3 || call.index_count%3 ||
           call.index_count>m->count-call.first_index)throw std::invalid_argument("Invalid mesh index range");
        cmd_->DrawIndexedInstanced(call.index_count?call.index_count:m->count-call.first_index,
                                    batch?call.instance_count:1,call.first_index,0,call.first_instance);
    }
    Image end(bool capture,bool vsync) override {
        if(!active_ || shadow_ || front_ready_ || offscreen_>=0 || range_open_) throw std::logic_error("Incomplete frame");
        auto& f=ring_[index_];
        if(!f.markers.empty()) cmd_->ResolveQueryData(queries_.Get(),D3D12_QUERY_TYPE_TIMESTAMP,
            2*ranges*index_,UINT(f.markers.size()*2),f.timestamps.Get(),0);
        Resource readback;
        D3D12_TEXTURE_COPY_LOCATION dest{};
        UINT64 bytes{};
        auto state=D3D12_RESOURCE_STATE_RENDER_TARGET;
        if(multisample_){
            state=capture?D3D12_RESOURCE_STATE_COPY_SOURCE:D3D12_RESOURCE_STATE_PRESENT;
            resolve(multisample_,f.buffer,color_format,D3D12_RESOURCE_STATE_PRESENT,state);
        }
        if(capture){
            auto d=f.buffer->GetDesc();
            dest.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            gpu_->GetCopyableFootprints(&d,0,1,0,&dest.PlacedFootprint,nullptr,nullptr,&bytes);
            readback=buffer(bytes,D3D12_HEAP_TYPE_READBACK,D3D12_RESOURCE_STATE_COPY_DEST);
            dest.pResource=readback.Get();
            D3D12_TEXTURE_COPY_LOCATION src{};
            src.pResource=f.buffer.Get();
            if(!multisample_)transition(cmd_.Get(),f.buffer.Get(),state,D3D12_RESOURCE_STATE_COPY_SOURCE);
            state=D3D12_RESOURCE_STATE_COPY_SOURCE;
            cmd_->CopyTextureRegion(&dest,0,0,0,&src,nullptr);
        }
        if(state!=D3D12_RESOURCE_STATE_PRESENT)transition(cmd_.Get(),f.buffer.Get(),state,D3D12_RESOURCE_STATE_PRESENT);
        run(cmd_.Get());
#ifdef GE_GPU_TESTS
        if(pending_release_){
            // The GPU cannot execute the submitted draw until this CPU signal.
            const auto ticket=signal();
            std::weak_ptr<Texture> weak=pending_release_->texture;
            std::weak_ptr<Mesh> mesh=pending_release_->mesh;
            pending_release_->texture.reset();
            pending_release_->mesh.reset();
            const bool retained=!weak.expired()&&!mesh.expired() && fence_->GetCompletedValue()<ticket;
            check(gate_->Signal(1),"open test gate");
            pending_release_=nullptr;
            if(!retained) throw std::logic_error("premature texture release");
        }
#endif
        auto hr=swap_->Present(vsync?1:0,0);
        f.ticket=signal();
        active_=false;
        check(hr,"Present",gpu_.Get());
        if(!capture) return {};
        wait(f.ticket);
        collect(f);
        Image image{width_,height_,std::vector<UINT8>(size_t(width_)*height_*4)};
        void* src{};
        D3D12_RANGE range{0,SIZE_T(bytes)};
        check(readback->Map(0,&range,&src),"readback map",gpu_.Get());
        const size_t row=width_*4, pitch=dest.PlacedFootprint.Footprint.RowPitch;
        for(UINT y=0;y<height_;++y)
            std::memcpy(image.rgba.data()+y*row,static_cast<UINT8*>(src)+y*pitch,row);
        D3D12_RANGE none{};
        readback->Unmap(0,&none);
        return image;
    }
    void idle() override {
        outside_frame();
        wait(signal());
        for(auto& f:ring_) {collect(f);f.retained.clear();}
    }
#ifdef GE_GPU_TESTS
    void test_retirement(Draw& call){
        if(!call.texture || call.texture.use_count()!=1) throw std::logic_error("test requires unique texture");
        if(!call.mesh||call.mesh.use_count()!=1)throw std::logic_error("test requires unique mesh");
        std::weak_ptr<Mesh> mesh=call.mesh;
        std::weak_ptr<Texture> weak=call.texture;
        begin({0,0,0,1}); draw(call);
        check(gpu_->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&gate_)),"test gate");
        check(queue_->Wait(gate_.Get(),1),"hold GPU");
        pending_release_=&call;
        try { end(false,false); } catch(...) { gate_->Signal(1); throw; }
        idle();
        if(!weak.expired()||!mesh.expired()) throw std::logic_error("leaked retired draw");
    }
    std::array<UINT64,5> test_stream_stats(){
        auto& c=*streamCache_;
        std::lock_guard lock(c.mutex);
        if(c.stored>c.limit||c.used>c.slots.size())throw std::logic_error("cache bound");
        return {c.hits[0],c.hits[1],c.misses[0],c.misses[1],c.stored};
    }
#endif
    void verify() override {
        if(!messages_) return;
        std::string issues;
        for(UINT64 i=0;i<messages_->GetNumStoredMessages();++i){
            SIZE_T n{};
            check(messages_->GetMessage(i,nullptr,&n),"GetMessage length");
            std::vector<std::byte> storage(n);
            auto* msg=reinterpret_cast<D3D12_MESSAGE*>(storage.data());
            check(messages_->GetMessage(i,msg,&n),"GetMessage");
            if(msg->Severity<=D3D12_MESSAGE_SEVERITY_WARNING) issues+=std::string(msg->pDescription)+"\n";
        }
        messages_->ClearStoredMessages();
        if(!issues.empty()) throw std::runtime_error("D3D12 validation:\n"+issues);
    }
};
} // namespace
#ifdef GE_GPU_TESTS
void test_texture_retirement(Device& device,Draw& call){ dynamic_cast<D3D&>(device).test_retirement(call); }
std::array<UINT64,5> test_stream_stats(Device& device){return dynamic_cast<D3D&>(device).test_stream_stats();}
void test_driver_error(bool oom){ check(oom?E_OUTOFMEMORY:DXGI_ERROR_DEVICE_REMOVED,"Injected HRESULT"); }
#endif
std::unique_ptr<Device> create_d3d12(platform::Surface surface,const Options& options){
    return std::make_unique<D3D>(surface,options);
}
} // namespace ge::rhi
