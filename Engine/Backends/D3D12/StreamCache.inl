// Meshes remain immutable. Only the final mesh owner releases these buffers.
// The frame ring retains every drawn mesh and every ray instance until the
// corresponding direct queue fence completes. No frame number predicts reuse.
struct StreamCache {
    enum Kind { upload, bottom };
    static constexpr UINT64 unit=65536,limit=128*1024*1024,largest=16*1024*1024;
    static UINT64 capacity(UINT64 bytes){
        if(bytes>largest)return bytes;
        return (bytes+unit-1)/unit*unit;
    }
    struct Slot {Resource resource;UINT64 size{};Kind kind{};};
    std::array<Slot,384> slots{};
    std::mutex mutex;
    size_t used{},cursor{};
    UINT64 stored{},hits[2]{},misses[2]{};
    bool trim(){
        std::lock_guard lock(mutex);
        if(!used)return false;
        while(used)slots[--used].resource.Reset();
        stored=0;
        return true;
    }
    Resource get(UINT64 bytes,Kind kind){
        if(bytes>largest)return {};
        const auto need=capacity(bytes);
        std::lock_guard lock(mutex);
        size_t best=used;
        for(size_t i=0;i<used;i++){
            const auto& s=slots[i];
            if(s.kind!=kind||s.size<need||s.size-need>need/2)continue;
            if(best==used||s.size<slots[best].size)best=i;
            if(s.size==need)break;
        }
        if(best==used){++misses[kind];return {};}
        auto item=std::move(slots[best]);
        --used;if(best!=used)slots[best]=std::move(slots[used]);
        stored-=item.size;++hits[kind];
        return std::move(item.resource);
    }
    void put(Resource&& buffer,Kind kind){
        if(!buffer)return;
        const auto size=buffer->GetDesc().Width;
        if(size>largest)return;
        std::lock_guard lock(mutex);
        // Bound both committed bytes and resource count, even on a sequence
        // of scenes with completely different mesh sizes.
        while(used==slots.size()||stored+size>limit){
            const auto k=cursor++%used;
            stored-=slots[k].size;
            --used;
            if(k!=used)slots[k]=std::move(slots[used]);
            slots[used].resource.Reset();
        }
        stored+=size;
        slots[used++]={std::move(buffer),size,kind};
    }
};
