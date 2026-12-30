// One contiguous allocation. Offsets are in 32-bit words. Copy pressure
// back once, after the last black sweep on the final level.
cbuffer Params : register(b0) {
    uint N; uint offsetP; uint nx; uint ny;
    uint nz; uint colour; uint records; uint count;
    uint scratch; uint first;
    uint pressureBase;
};
RWByteAddressBuffer arena : register(u0);
float get(uint index){return asfloat(arena.Load(4*index));}
void put(uint index,float x){arena.Store(4*index,asuint(x));}

// The physical solution stays at word zero. During remeshing only a
// second pressure range is written, leaving that solution intact.
// offsetP splits the two grids. nx/ny hold scale bit patterns, colour
// selects zero pressure and nz selects zero divergence before scattering.
[numthreads(256,1,1)]
void prepare(uint i:SV_DispatchThreadID){
    if(i>=N)return;
    if(colour)arena.Store(4*(pressureBase+i),0);
    else{
        precise float multiplier=asfloat(i<offsetP?nx:ny);
        if(multiplier!=1.0f){
            precise float value=get(i)*multiplier;
            put(i,value);
        }
    }
    if(nz)arena.Store(4*(N+i),0);
}
// Unique destination indices, disjoint from the record range itself.
[numthreads(128,1,1)]
void scatter(uint i:SV_DispatchThreadID){
    if(i>=count)return;
    uint2 entry=arena.Load2(4*(records+2*i));
    arena.Store(4*entry.x,entry.y);
}
float potential(uint i){return get(pressureBase+i);}

[numthreads(16,4,2)]
void iterate(uint3 t:SV_DispatchThreadID){
    uint x=(t.x<<1)+((t.y+t.z+colour)&1);
    if(x>=nx||t.y>=ny||t.z>=nz)return;
    uint sy=nx+2,sz=(ny+2)*sy;
    uint i=offsetP+(x+1)+(t.y+1)*sy+(t.z+1)*sz;
    precise float d=get(2*N+i);
    if(d==0.0)return;
    precise float a=potential(i-1)+potential(i+1);
    precise float b=potential(i-sy)+potential(i+sy);
    precise float c=potential(i-sz)+potential(i+sz);
    precise float target=(((a+b)+c)-get(N+i))*d;
    precise float p=potential(i);
    precise float next=p+1.72f*(target-p);
    put(pressureBase+i,next);
}

// R18 uses a rounded float division by six. A reciprocal multiply
// can move a value by one ulp. Normalise the mantissa and divide by
// three with integer rounding to keep the CPU and GPU trajectories equal.
float sixth(float f){
    uint bits=asuint(f),e=(bits>>23)&255u,m=(bits&0x7fffffu)|0x800000u;
    if(e<4u)return f/6.0f;
    uint shift=m>=0xc00000u?1u:2u;
    uint v=((m<<shift)+1u)/3u;
    return asfloat((bits&0x80000000u)|((e-shift-1u)<<23)|(v&0x7fffffu));
}
float original(uint i,uint k){
    if(first!=0u){float r=get(N+i);put(scratch+k,r);return r;}
    return get(scratch+k);
}
[numthreads(128,1,1)]
void restrictRhs(uint k:SV_DispatchThreadID){
    if(k>=count)return;
    uint addr=4*(records+5*k);
    uint i=arena.Load(addr);
    uint4 q=arena.Load4(addr+4);
    precise float sum=potential(q.x)+potential(q.y);
    sum+=potential(q.z);sum+=potential(q.w);
    precise float rhs=original(i,k)-sixth(sum);
    put(N+i,rhs);
}
// Each fine boundary cell has one writer. At edges/corners apply up
// to three neighbours in the same order as the serial implementation.
[numthreads(128,1,1)]
void prolongRhs(uint k:SV_DispatchThreadID){
    if(k>=count)return;
    uint4 q=arena.Load4(4*(records+4*k));
    precise float r=original(q.x,k);
    r-=(4.0f/3.0f)*potential(q.y);
    if(q.z)r-=(4.0f/3.0f)*potential(q.z);
    if(q.w)r-=(4.0f/3.0f)*potential(q.w);
    put(N+q.x,r);
}
