// Inside D3D. Called on the graphics queue after the frame's fence has completed.
// Immutable geometry lives with its mesh, moving instances live with the frame.
void ray_scene(std::span<const RayInstance> items) override {
    if(!active_||!stats_.inlineRays||items.empty()||items.size()>65535||rayAddress_)
        throw std::logic_error("invalid inline ray scene");
    auto& f=ring_[index_];
    auto allocate=[&](UINT64 bytes,State state){
        if(!bytes)throw std::runtime_error("empty acceleration structure");
        auto d=image_desc(1,1,DXGI_FORMAT_UNKNOWN,D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
        d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
        d.Width=bytes;d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        return resource(d,state,D3D12_HEAP_TYPE_DEFAULT);
    };
    auto build=[&](D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS inputs,Resource& result,bool streamed=false){
        D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO sizes{};
        rayDevice_->GetRaytracingAccelerationStructurePrebuildInfo(&inputs,&sizes);
        auto ensure=[&](Resource& slot,UINT64 bytes,State state){
            if(slot&&slot->GetDesc().Width>=bytes)return;
            if(slot)f.rayRetired.push_back(slot);
            slot=allocate(bytes,state);
        };
        // Reuse storage only. A new dynamic mesh always rebuilds its BLAS
        // from the updated vertex and index data, including changed ranges.
        const auto bytes=sizes.ResultDataMaxSizeInBytes;
        if(streamed&&!result&&bytes)result=streamCache_->get(bytes,StreamCache::bottom);
        ensure(result,streamed?StreamCache::capacity(bytes):bytes,D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE);
        ensure(f.rayScratch,sizes.ScratchDataSizeInBytes,D3D12_RESOURCE_STATE_COMMON);
        D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC desc{};
        desc.Inputs=inputs;
        desc.DestAccelerationStructureData=result->GetGPUVirtualAddress();
        desc.ScratchAccelerationStructureData=f.rayScratch->GetGPUVirtualAddress();
        rayList_->BuildRaytracingAccelerationStructure(&desc,0,nullptr);
        // Order both AS reads and the next build's reuse of the same scratch buffer.
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type=D3D12_RESOURCE_BARRIER_TYPE_UAV;
        cmd_->ResourceBarrier(1,&barrier);
    };
    std::vector<D3D12_RAYTRACING_INSTANCE_DESC> instances;
    instances.reserve(items.size());
    for(auto& item:items){
        auto* m=dynamic_cast<NativeMesh*>(item.mesh.get());
        if(!m||item.first>=m->count||item.first%3||!item.count||item.count%3||item.count>m->count-item.first)
            throw std::invalid_argument("invalid ray mesh range");
        auto& blas=m->accel[{item.first,item.count}];
        if(!blas){
            D3D12_RAYTRACING_GEOMETRY_DESC geom{};
            geom.Type=D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;
            geom.Flags=D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE;
            auto& tri=geom.Triangles;
            tri.IndexBuffer=m->ib.BufferLocation+UINT64(item.first)*4;
            tri.IndexFormat=DXGI_FORMAT_R32_UINT;tri.IndexCount=item.count;
            tri.VertexBuffer={m->vb.BufferLocation,sizeof(Vertex)};
            tri.VertexFormat=DXGI_FORMAT_R32G32B32_FLOAT;
            tri.VertexCount=m->vb.SizeInBytes/UINT(sizeof(Vertex));
            D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS info{};
            info.Type=D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
            info.Flags=D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
            info.NumDescs=1;info.pGeometryDescs=&geom;
            build(info,blas,!m->cache.expired());
        }
        auto& dst=instances.emplace_back();
        std::memcpy(dst.Transform,item.transform.data(),sizeof(dst.Transform));
        dst.InstanceMask=255;dst.AccelerationStructure=blas->GetGPUVirtualAddress();
        f.retained.push_back(item.mesh);
    }
    const UINT64 bytes=instances.size()*sizeof(instances[0]);
    if(!f.rayInstances||f.rayInstances->GetDesc().Width<bytes)
        f.rayInstances=buffer(std::max<UINT64>(bytes,4096),D3D12_HEAP_TYPE_UPLOAD,D3D12_RESOURCE_STATE_GENERIC_READ);
    void* mapped{};
    D3D12_RANGE empty{};
    check(f.rayInstances->Map(0,&empty,&mapped),"map ray instances");
    std::memcpy(mapped,instances.data(),bytes);
    f.rayInstances->Unmap(0,nullptr);
    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS scene{};
    scene.Type=D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;
    scene.Flags=D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_BUILD;
    scene.InstanceDescs=f.rayInstances->GetGPUVirtualAddress();
    scene.NumDescs=UINT(instances.size());
    build(scene,f.rayScene);
    // Keep the AS writes and inline reads in separate ExecuteCommandLists
    // calls on the same direct queue. A UAV barrier alone produced sporadic
    // missing shadows on moving scenes. Never wait here or reset the allocator:
    // the frame ticket after the lighting submission protects both lists.
    run(cmd_.Get());
    start_graphics(f);
    bind_output(output_);
    rayAddress_=f.rayScene->GetGPUVirtualAddress();
}
