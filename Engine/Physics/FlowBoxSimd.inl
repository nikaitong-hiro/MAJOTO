// Compiled for the baseline ISA. Only the functions below use AVX, after
// checking hardware and OS support. Other platforms retain the scalar kernel.
#if defined(_M_X64) && defined(_MSC_VER) && !defined(_M_ARM64EC) && !defined(__clang__)
#include <immintrin.h>
#include <atomic>
#include <system_error>
#include <thread>
namespace {
class FlowWorkers {
    static constexpr int maxThreads=8;
    // The submitter participates. One pool per process, initialized only on
    // large grids. Concurrent callers fall back to local slices. Dispatch is
    // synchronous: a sweep never reads a partially updated opposite colour.
#pragma warning(push)
#pragma warning(disable:4324) // Deliberate cache-line separation for the polling words.
    struct alignas(64) Worker {
        std::thread thread;
        std::atomic<int> state{0}; // 0 ready, 1 working, 2 stopping, -1 parked
    };
#pragma warning(pop)
    std::array<Worker,maxThreads-1> workers;
    std::atomic_flag busy=ATOMIC_FLAG_INIT;
    int count=1;
    // The work descriptor is immutable between posting state=1 to the
    // first worker and acquiring completion from the last one. A parked
    // worker has already released all its writes for the previous slice.
    void* args{};
    void (*call)(void*,int,int){};
    int layers{};
    void run(int id) noexcept {
        Worker& w=workers[id-1];
        for(;;){
            int value=0;
            for(int i=0;i<512;i++){
                value=w.state.load(std::memory_order_acquire);
                if(value)break;
                _mm_pause();
            }
            if(!value&&w.state.compare_exchange_strong(value,-1)){
                w.state.wait(-1);
                value=w.state.load(std::memory_order_acquire);
            }
            if(value==2)break;
            call(args,id*layers/count,(id+1)*layers/count);
            w.state.store(0,std::memory_order_release);
        }
    }
    static void send(Worker& w,int value){
        if(w.state.exchange(value,std::memory_order_acq_rel)==-1)w.state.notify_one();
    }
public:
    FlowWorkers(){
        const auto n=std::min<unsigned>(std::thread::hardware_concurrency()/2,maxThreads);
        for(int i=1;i<int(n);++i)try{
            workers[i-1].thread=std::thread(&FlowWorkers::run,this,i);
            ++count;
        }catch(const std::system_error&){break;}
    }
    ~FlowWorkers(){
        for(int i=0;i<count-1;i++)send(workers[i],2);
        for(int i=0;i<count-1;i++)workers[i].thread.join();
    }
    template<class F> void split(int n,F& fn) noexcept {
        if(count<2||busy.test_and_set(std::memory_order_acquire)){fn(0,n);return;}
        args=&fn;layers=n;
        call=[](void* p,int lo,int hi){(*static_cast<F*>(p))(lo,hi);};
        for(int i=0;i<count-1;i++)send(workers[i],1);
        fn(0,n/count);
        for(int i=0;i<count-1;i++){
            int spins=0;
            while(workers[i].state.load(std::memory_order_acquire)==1){
                if(++spins<2048)_mm_pause();
                else std::this_thread::yield();
            }
        }
        busy.clear(std::memory_order_release);
    }
};
FlowWorkers& team(){static FlowWorkers pool;return pool;}
// Independent reductions. Partition whole sums, never the summands.
template<class F> void independent(int n,bool enabled,F fn){
    if(!enabled||n<2){for(int i=0;i<n;++i)fn(i);return;}
    auto jobs=[&](int lo,int hi)noexcept{for(int i=lo;i<hi;++i)fn(i);};
    team().split(n,jobs);
}
template<class F> void slices(int n,bool enabled,F fn){
    if(!enabled||n<64){fn(0,n);return;}
    team().split(n,fn);
}
}

#include <intrin.h>
#pragma warning(push)
#pragma warning(disable: 4752)
#define MAJOTO_FLOW_AVX
namespace {
bool flowAvx(){
    int cpu[4]{};
    __cpuid(cpu,1);
    constexpr int flags=(1<<27)|(1<<28);
    return (cpu[2]&flags)==flags&&(_xgetbv(0)&6)==6;
}

// Eight adjacent MAC faces per vector. Separate arrays avoid gathered
// loads. Keep operations in scalar order, including the CFL reduction and
// the three contributions to the donor-cell transport. No AVX2 or FMA.
using Faces3=std::array<std::vector<float>,3>;
inline __m256 openFaces(const unsigned char* flags,int axis){
    const auto z=_mm_setzero_si128();
    const auto bit=_mm_set1_epi32(1<<axis);
    auto packed=_mm_loadl_epi64(reinterpret_cast<const __m128i*>(flags));
    const auto pairs=_mm_unpacklo_epi8(packed,z);
    const auto lo=_mm_cmpeq_epi32(_mm_and_si128(_mm_unpacklo_epi16(pairs,z),bit),z);
    const auto hi=_mm_cmpeq_epi32(_mm_and_si128(_mm_unpackhi_epi16(pairs,z),bit),z);
    return _mm256_insertf128_ps(_mm256_castps128_ps256(_mm_castsi128_ps(lo)),_mm_castsi128_ps(hi),1);
}
__declspec(noinline) float transportSlab(const Faces3& u,Faces3& derivative,const unsigned char* flags,
    const float* flow,float edge,int nx,int ny,int nz,int first,int end){
    const int sy=nx+2,sz=sy*(ny+2),step[]={1,sy,sz};
    auto largest=_mm256_set1_ps(edge);
    const auto half=_mm256_set1_ps(.5f),minus=_mm256_set1_ps(-.5f),zero=_mm256_setzero_ps();
    for(int k=first;k<end;k++)for(int j=0;j<ny;j++){
        const int row=1+(j+1)*sy+(k+1)*sz;
        for(int a=0;a<3;a++){
            const auto* f=u[a].data();
            auto* out=derivative[a].data();
            if((a==1&&!j)||(a==2&&!k)){
                for(int i=0;i<nx;i++)out[row+i]=a==1?0.f:edge*(flow[a]-f[row+i]);
            }else for(int q=row;q<row+nx;q+=8){
                const auto own=_mm256_loadu_ps(f+q);
                auto delta=zero,speed=zero;
                for(int b=0;b<3;b++){
                    const auto* carrier=u[b].data()+q;
                    const int s=step[b],t=step[a];
                    auto l=_mm256_add_ps(_mm256_loadu_ps(carrier-t),_mm256_loadu_ps(carrier));
                    auto h=_mm256_add_ps(_mm256_loadu_ps(carrier+s-t),_mm256_loadu_ps(carrier+s));
                    const auto left=_mm256_max_ps(_mm256_mul_ps(half,l),zero);
                    const auto right=_mm256_max_ps(_mm256_mul_ps(minus,h),zero);
                    speed=_mm256_add_ps(speed,_mm256_add_ps(left,right));
                    auto dl=_mm256_sub_ps(_mm256_loadu_ps(f+q-s),own);
                    auto dr=_mm256_sub_ps(_mm256_loadu_ps(f+q+s),own);
                    delta=_mm256_add_ps(delta,_mm256_add_ps(_mm256_mul_ps(left,dl),_mm256_mul_ps(right,dr)));
                }
                const auto active=openFaces(flags+q,a);
                if(!a&&q==row)speed=_mm256_blend_ps(speed,zero,1);
                largest=_mm256_max_ps(largest,_mm256_and_ps(active,speed));
                _mm256_storeu_ps(out+q,_mm256_and_ps(active,delta));
            }
            if(!a){
                out[row]=edge*(flow[0]-f[row]);
                out[row+nx]=edge*(flow[0]-f[row+nx]);
            }else if((a==1&&j==ny-1)||(a==2&&k==nz-1)){
                for(int q=row+step[a];q<row+step[a]+nx;q++)out[q]=edge*(flow[a]-f[q]);
            }
        }
    }
    float lanes[8];_mm256_storeu_ps(lanes,largest);
    _mm256_zeroupper();
    return *std::max_element(lanes,lanes+8);
}
// Each slab owns its low faces plus the exterior high face of the last
// row or plane. No worker writes a neighbouring slab's contribution.
template<bool project>
__declspec(noinline) void advanceSlab(Faces3& u,const Faces3& derivative,const unsigned char* flags,
    const float* pressure,float interval,int nx,int ny,int nz,int first,int end){
    const int sy=nx+2,sz=sy*(ny+2),step[]={1,sy,sz};
    const auto dt=_mm256_set1_ps(interval);
    for(int k=first;k<end;k++)for(int j=0;j<ny;j++){
        const int row=1+(j+1)*sy+(k+1)*sz;
        for(int a=0;a<3;a++){
            auto* f=u[a].data();
            const auto* d=derivative[a].data();
            for(int q=row;q<row+nx;q+=8){
                auto v=_mm256_loadu_ps(f+q);
                if constexpr(project){
                    auto diff=_mm256_sub_ps(_mm256_loadu_ps(pressure+q),_mm256_loadu_ps(pressure+q-step[a]));
                    v=_mm256_sub_ps(v,_mm256_and_ps(openFaces(flags+q,a),diff));
                }else v=_mm256_add_ps(v,_mm256_mul_ps(dt,_mm256_loadu_ps(d+q)));
                _mm256_storeu_ps(f+q,v);
            }
            if(!a||(a==1&&j==ny-1)||(a==2&&k==nz-1)){
                for(int q=row+(a?0:nx-1);q<row+nx;q++){
                    const int dst=q+step[a];
                    if constexpr(project)f[dst]+=pressure[q];
                    else f[dst]+=interval*d[dst];
                }
            }
        }
    }
    _mm256_zeroupper();
}

// Each colour has its own halo. Pack consecutive pairs in x, reversing
// the two streams for rows starting with a black cell. The two rows have
// equal length. Neighbours in y and z always have the same packed x.
__declspec(noinline) void solveColours(float* pressure,const float* rhs,const float* inv,float* work,
                          int nx,int ny,int nz,int iterations){
    const int sy=nx+2,sz=sy*(ny+2);
    // Rows are rounded to eight packed values. Padding and solid cells
    // have zero diagonal and start at zero, preserving the ghost pressure.
    const int w=nx/2,row=(w+7)/8*8+2,plane=row*(ny+2),span=plane*(nz+2);
    float* src=work+2*span;
    float* diag=work+4*span;
    slices(nz,nx*ny*nz>=65536,[&](int loZ,int hiZ){
        for(int z=loZ+1;z<=hiZ;z++)for(int y=1;y<=ny;y++){
            const int q=1+y*sy+z*sz;
            const int a=1+y*row+z*plane+((y+z)&1)*span;
            const int b=a+(((y+z)&1)?-span:span);
            for(int x=0;x<w;x+=4){
                const int i=q+2*x;
                const auto p0=_mm_loadu_ps(pressure+i),p1=_mm_loadu_ps(pressure+i+4);
                const auto r0=_mm_loadu_ps(rhs+i),r1=_mm_loadu_ps(rhs+i+4);
                const auto d0=_mm_loadu_ps(inv+i),d1=_mm_loadu_ps(inv+i+4);
                _mm_storeu_ps(work+a+x,_mm_shuffle_ps(p0,p1,136));
                _mm_storeu_ps(work+b+x,_mm_shuffle_ps(p0,p1,221));
                _mm_storeu_ps(src+a+x,_mm_shuffle_ps(r0,r1,136));
                _mm_storeu_ps(src+b+x,_mm_shuffle_ps(r0,r1,221));
                _mm_storeu_ps(diag+a+x,_mm_shuffle_ps(d0,d1,136));
                _mm_storeu_ps(diag+b+x,_mm_shuffle_ps(d0,d1,221));
            }
        }
    });
    const auto omega=_mm256_set1_ps(1.72f);
    for(int s=0;s<2*iterations;s++){
        const int side=(s&1)*span;
        const float* other=work+span-side;
        slices(nz,nx*ny*nz>=65536,[&](int start,int end){
            for(int z=1+start;z<=end;z++){
                for(int y=1;y<=ny;y++){
                    const int q=1+y*row+z*plane;
                    const int offset=((y+z+s)&1)?1:-1;
                    for(int u=q;u<q+w;u+=8){
                        const int j=u+side;
                        const float* v=other+u;
                        auto xsum=_mm256_add_ps(_mm256_loadu_ps(v),_mm256_loadu_ps(v+offset));
                        auto ysum=_mm256_add_ps(_mm256_loadu_ps(v-row),_mm256_loadu_ps(v+row));
                        auto zsum=_mm256_add_ps(_mm256_loadu_ps(v-plane),_mm256_loadu_ps(v+plane));
                        auto sum=_mm256_add_ps(_mm256_add_ps(xsum,ysum),zsum);
                        auto val=_mm256_loadu_ps(work+j);
                        auto target=_mm256_mul_ps(_mm256_sub_ps(sum,_mm256_loadu_ps(src+j)),_mm256_loadu_ps(diag+j));
                        _mm256_storeu_ps(work+j,_mm256_add_ps(val,_mm256_mul_ps(omega,_mm256_sub_ps(target,val))));
                    }
                }
            }
        });
    }
    slices(nz,nx*ny*nz>=65536,[&](int loZ,int hiZ){
        for(int z=loZ+1;z<=hiZ;z++)for(int y=1;y<=ny;y++){
            const int q=1+y*sy+z*sz;
            const int a=1+y*row+z*plane+((y+z)&1)*span;
            const int b=a+(((y+z)&1)?-span:span);
            for(int x=0;x<w;x+=4){
                const auto lo=_mm_loadu_ps(work+a+x),hi=_mm_loadu_ps(work+b+x);
                _mm_storeu_ps(pressure+q+2*x,_mm_unpacklo_ps(lo,hi));
                _mm_storeu_ps(pressure+q+2*x+4,_mm_unpackhi_ps(lo,hi));
            }
        }
    });
    _mm256_zeroupper();
}
}
#pragma warning(pop)
#else
namespace {
template<class F> void slices(int n,bool,F fn){fn(0,n);}
template<class F> void independent(int n,bool,F fn){for(int i=0;i<n;++i)fn(i);}
}
#endif
