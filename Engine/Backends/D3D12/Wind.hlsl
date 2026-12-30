// Global MAC layout: pressure, RHS and diagonal share the pressure kernels.
// Velocity, derivatives and the final pre-projection residual stay separate.
// Positions are interior indices, each level has a one-cell ghost layer.
cbuffer Domain : register(b0) {
    uint N; uint base; uint nx; uint ny;
    uint nz; uint U; uint flags; uint sites;
    uint meter; uint walls; uint samples; uint joins;
    uint links; uint parentY; uint parentZ; uint mode;
    uint3 origin; uint split;
    float3 ambient; float edge;
    float interval; float rescale; uint lastStep; uint spare;
};
RWByteAddressBuffer arena : register(u0);
float get(uint i){return asfloat(arena.Load(4*i));}
void put(uint i,float v){arena.Store(4*i,asuint(v));}
uint flag(uint i){return (arena.Load(4*(flags+(i>>2)))>>((i&3)*8))&255;}
uint3 pitch(){return uint3(1,nx+2,(nx+2)*(ny+2));}
uint cell(uint3 t){uint3 s=pitch();return base+t.x+1+(t.y+1)*s.y+(t.z+1)*s.z;}
uint v(uint i,uint a){return U+a*N+i;}
uint d(uint i,uint a){return U+(a+3)*N+i;}
bool outside(uint3 t){return any(t>=uint3(nx,ny,nz));}
void maximum(uint word,float value){
    // Nonnegative finite numbers compare in unsigned bit order. Ignore
    // the sign on zero. Preserve a nonfinite result for host validation.
    uint bits=isfinite(value)?(asuint(value)&0x7FFFFFFFu):0x7F800000u;
    uint peak=WaveActiveMax(bits);
    if(WaveIsFirstLane())arena.InterlockedMax(4*(meter+word),peak);
}

[numthreads(8,4,4)]
void derivative(uint3 t:SV_DispatchThreadID){
    if(outside(t))return;
    uint3 step=pitch(),dim=uint3(nx,ny,nz);
    uint q=cell(t),mask=flag(q);
    precise float rate=edge;
    [unroll] for(uint a=0;a<3;a++){
        uint r=q-step[a];
        if(t[a]+1==dim[a]){
            uint high=q+step[a];
            precise float highRate=edge*(ambient[a]-get(v(high,a)));
            put(d(high,a),highRate);
        }
        precise float own=get(v(q,a)),delta=0.0f,speed=0.0f;
        if(!(mask&(1u<<a))){
            if(t[a]==0)delta=edge*(ambient[a]-own);
            else{
                [unroll] for(uint b=0;b<3;b++){
                    uint s=step[b];
                    precise float l=max(.5f*(get(v(r,b))+get(v(q,b))),0.f);
                    precise float h=max(-.5f*(get(v(r+s,b))+get(v(q+s,b))),0.f);
                    speed+=l+h;
                    delta+=l*(get(v(q-s,a))-own)+h*(get(v(q+s,a))-own);
                }
                rate=max(rate,speed);
            }
        }
        put(d(q,a),delta);
    }
    maximum(base?1:0,rate);
}

[numthreads(128,1,1)]
void contacts(uint i:SV_DispatchThreadID){
    if(i<walls && mode==0){
        uint q=arena.Load(4*(sites+i));
        put(meter+3+i,get(q));
    }
    if(i>=samples)return;
    uint slot=arena.Load(4*(sites+walls+i)),at=meter+3+walls+i;
    if(mode==0){
        put(at,get(U+slot));
        put(at+samples,get(U+3*N+slot));
    }else put(U+3*N+slot,get(at+samples));
}

[numthreads(8,4,4)]
void transport(uint3 t:SV_DispatchThreadID){
    if(outside(t))return;
    uint q=cell(t);
    [unroll] for(uint a=0;a<3;a++){
        precise float moved=get(v(q,a))+interval*get(d(q,a));
        put(v(q,a),moved);
        if(t[a]+1==uint3(nx,ny,nz)[a]){
            uint high=q+pitch()[a];
            precise float x=get(v(high,a))+interval*get(d(high,a));
            put(v(high,a),x);
        }
    }
}

[numthreads(8,4,4)]
void divergence(uint3 t:SV_DispatchThreadID){
    if(outside(t))return;
    uint q=cell(t);
    uint3 s=pitch(),dim=uint3(nx,ny,nz);
    // Fill transverse ghosts only. Keep the normal velocities solved at
    // the open ends and the slip velocities below the floor.
    [unroll] for(uint a=0;a<3;a++){
        [unroll] for(uint b=0;b<3;b++){
            if(t[a]==0)put(v(q-s[a],b),a==1?(b==1?0.f:get(v(q,b))):ambient[b]);
            if(t[a]+1==dim[a] && a!=b)put(v(q+s[a],b),ambient[b]);
        }
    }
    precise float rhs=(get(v(q+1,0))-get(v(q,0)))+(get(v(q+s.y,1))-get(v(q,1)))+
                      (get(v(q+s.z,2))-get(v(q,2)));
    precise float prior=get(q)*rescale;
    bool covered=links!=0 && base==0 && get(2*N+q)==0.f;
    put(q,covered?0.f:prior);
    put(N+q,covered?0.f:rhs);
    // A subsequent remapping projection needs zero residual inside the
    // covered parent block. Only exterior entries contribute to the norm.
    if(lastStep)put(U+6*N+q,covered?0.f:rhs);
}

[numthreads(8,4,4)]
void correctVelocity(uint3 t:SV_DispatchThreadID){
    if(outside(t))return;
    uint q=cell(t),mask=flag(q);
    uint3 s=pitch(),dim=uint3(nx,ny,nz);
    [unroll] for(uint a=0;a<3;a++){
        if(!(mask&(1u<<a))){
            precise float value=get(v(q,a))-(get(q)-get(q-s[a]));
            put(v(q,a),value);
        }
        if(t[a]+1==dim[a]){
            uint high=q+s[a];
            precise float x=get(v(high,a))+get(q);
            put(v(high,a),x);
        }
    }
}
[numthreads(8,4,4)]
void peakVelocity(uint3 t:SV_DispatchThreadID){
    if(outside(t))return;
    uint q=cell(t);
    precise float x=get(v(q,0)),y=get(v(q,1)),z=get(v(q,2));
    precise float speed=x*x+y*y+z*z;
    maximum(2,get(2*N+q)!=0.f?speed:0.f);
}

// Exact rounded binary32 division by 3 for ordinary normal values. This
// uses the same integer rounding as the pressure exchange kernel.
float third(float f){
    uint bits=asuint(f),e=(bits>>23)&255u,m=(bits&0x7fffffu)|0x800000u;
    if(e<3u)return f/3.0f;
    uint shift=m>=0xc00000u?1u:2u;
    uint value=((m<<shift)+1u)/3u;
    return asfloat((bits&0x80000000u)|((e-shift)<<23)|(value&0x7fffffu));
}
// mode 0: interpolate tangent ghosts; 1: transport rate on a split face;
// 2: pressure correction for the shared interface. Each output is unique.
[numthreads(128,1,1)]
void interfaceFaces(uint i:SV_DispatchThreadID){
    if(i>=links)return;
    uint addr=4*(joins+5*i);
    uint c=arena.Load(addr);
    uint4 child=arena.Load4(addr+4);
    uint3 s=pitch(),p=uint3(1,parentY,parentZ);
    uint axis=(child.y-child.x)==s.y?0:((child.y-child.x)==s.z?1:2);
    uint loc=child.x-base;
    uint3 coord=uint3(loc%s.y,(loc%s.z)/s.y,loc/s.z);
    bool low=coord[axis]==1;
    uint side=low?0:s[axis];
    [unroll] for(uint h=0;h<4;h++){
        uint f=child[h];
        if(mode==0){
            uint dst=low?f-s[axis]:f+s[axis];
            [unroll] for(uint m=0;m<2;m++){
                uint b=(axis+1+m)%3;
                precise float x=get(v(c,b));
                if(h&(1u<<m))x=.5f*(x+get(v(c+p[b],b)));
                put(v(dst,b),x);
            }
        }else if(mode==1)put(d(f+side,axis),.5f*get(d(c+(low?p[axis]:0),axis)));
        else{
            uint q=v(f+side,axis);
            precise float x=get(q)+(low?1.f:-1.f)*((4.f/3.f)*get(c)+third(get(f)));
            put(q,x);
        }
    }
}

float meanFace(uint start,uint y,uint z){
    precise double sum=(double)get(start);
    sum+=(double)get(start+y);sum+=(double)get(start+z);sum+=(double)get(start+y+z);
    return (float)(sum*.25L);
}
[numthreads(8,4,4)]
void mergeCells(uint3 t:SV_DispatchThreadID){
    uint3 dim=uint3(nx,ny,nz)/2;
    if(any(t>=dim))return;
    uint3 s=pitch(),p=uint3(1,parentY,parentZ);
    uint3 pos=t+origin+1;
    uint q=pos.x+pos.y*parentY+pos.z*parentZ;
    uint f=cell(2*t);
    [unroll] for(uint a=0;a<3;a++){
        uint start=v(f,a),y=s[(a+1)%3],z=s[(a+2)%3];
        put(v(q,a),meanFace(start,y,z));
        if(t[a]+1==dim[a])put(v(q+p[a],a),meanFace(start+2*s[a],y,z));
    }
    if(lastStep){
        precise double sum=0.;
        [unroll] for(uint i=0;i<2;i++)[unroll] for(uint j=0;j<2;j++)[unroll] for(uint k=0;k<2;k++)
            sum+=(double)get(f+i+j*s.y+k*s.z);
        put(q,(float)(sum*.0625L));
    }
}
