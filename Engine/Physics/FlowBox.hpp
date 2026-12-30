#pragma once
#include "Core/Math.hpp"
#include "Physics/PressureSolver.hpp"
#include <array>
#include <memory>
#include <span>
#include <vector>

namespace ge::physics {
class FlowPatch;
// A local, low-speed, body-frame domain in metres. Velocity components
// live on the low faces of a staggered cell. Pressure lives at its centre.
class FlowBox {
public:
    using V=math::Vec3;
    struct Report {
        // Totals include pressure plus the optional wall tractions.
        V force{},moment{},pressureForce{},pressureMoment{},shear{},shearMoment{};
        V fluidShear{},fluidShearMoment{};
        double dissipatedW{},surfaceW{},fluidW{},maxYplus{},frictionPeakPa{};
        int movingFaces{},normalFaces{};
        double normalPeak{},pressureW{}; // m/s and W delivered to the moving wall
        double before{},after{},peak{},minPa{},maxPa{};
        int solids{},faces{},iterations{},substeps{};
        double maxCourant{};
    };
    // Low-Mach equilibrium wall closure. Velocity is prescribed relative to
    // the obstacle frame. Only the tangential component is used. The velocity
    // span is borrowed for the duration of a call, in exposed-wall order.
    // In the grid frame. Prescribe normal fluxes on obstacle faces only.
    // The tangential skin field can additionally include belt motion.
    // Per-solid-cell labels in mask order. Velocity is relative to the
    // rigid frame, evaluated at the actual staggered face in grid space.
    struct Rate {
        V x{},y{},z{},offset{};
        V at(V p)const{return offset+x*p.x+y*p.y+z*p.z;}
    };
    struct Parts {
        std::array<Rate,256> rates{};
        std::vector<unsigned char> owner;
    };
    using Field=std::shared_ptr<const Parts>;
    struct Boundary {
        V linear{},angular{},pivot{};
        // Extend rigid motion to transport donors just inside the wall.
        bool extendVelocity{};
        Field parts{};
        V at(V point)const{return linear+math::cross(angular,point-pivot);}
    };
    struct Skin {
        double mu{}; // Pa s. Zero disables wall shear entirely.
        std::span<const V> velocity{};
        // Optional interval-mean tangential load per face in N. Separate
        // storage from velocity, for driving generalized coordinates.
        std::span<V> faceForce{};
        Boundary boundary{};
        std::span<V> facePressure{}; // interval-mean normal force in N
    };
    struct FaceInfo {V centre,normal;}; // normal points out of the gas
    int wallCount()const{return int(faces.size());}
    FaceInfo wall(int index)const;
    // Interior mask index of the solid directly across this gas face.
    int wallOwner(int index)const{return faces.at(size_t(index)).owner;}
    // |tau| / |tangential slip|, including the viscous limit at zero speed.
    static double friction(double slip,double distance,double rho,double mu);
    // Serial is the portable reference kernel. Automatic may use packed
    // SIMD pressure sweeps and parallel layers on supported Windows CPUs.
    enum class Execution {automatic,serial};
    FlowBox(int nx,int ny,int nz,double spacing,Execution path=Execution::automatic);
    // An opt-in accelerator. Serial always remains an independent reference.
    void setPressureSolver(std::shared_ptr<PressureSolver> backend){
        if(execution!=Execution::serial)solver=std::move(backend);
    }
    std::shared_ptr<PressureSolver> pressureSolver()const{return solver;}
    struct Timings {
        // Wall clock, milliseconds. Disjoint stages within a projection.
        double tendency{},traction{},transport{},assemble{},solve{},correct{},seam{},residual{},loads{};
        double detect{},topology{},wall{},history{};
        std::uint64_t projections{},localRemaps{},fullRemaps{},changedCells{},rebuiltCells{},remapCells{};
    };
    Timings timings()const{return cost;}
    bool vectorized()const{return !packed.empty();}
    // Run independent Z ranges synchronously, using the same worker
    // budget as transport. Jobs write only their own disjoint output.
    template<class F>void layers(F job)const{
        static_assert(noexcept(job(0,0)));
        mapLayers(&job,[](void* state,int lo,int stop)noexcept{(*static_cast<F*>(state))(lo,stop);});
    }
    int count(int axis)const{return dim.at(axis);}
    double spacing()const{return dx;}
    V point(int i,int j,int k)const{
        return centre+V{(i+.5-.5*dim[0])*dx,(j+.5)*dx,(k+.5-.5*dim[2])*dx};
    }
    int number(V point)const; // interior mask order
    bool contains(V p)const;
    bool blocked(V p)const;
    V velocity(V p)const;
    // Disturbance relative to the last inlet, smoothly matched at open
    // boundaries. Outside, in an obstacle and before the first solve: zero.
    V disturbance(V point,double blendMetres)const;
    double pressure(V p)const;
    void mask(std::span<const unsigned char> body);
    // Move the obstacle at a tick boundary. Only the change in divergence
    // is projected. The pressure history and last physical time step survive.
    struct Transfer {
        int exposed{},covered{},opened{},interpolated{},preserved{},sweeps{};
        int rebuilt{};bool local{};
        double before{},after{};
    };
    // Supply the previous rates on the new labels when a part has moved.
    Transfer remap(std::span<const unsigned char> body,int iterations=80,Field relabel={});
    void reset(V inlet);
    // Outer sides and roof are open. The floor is impermeable and slip.
    // Resolve an imposed mask or inlet without advancing time or applying an impulse.
    double condition(int iterations=100);
    double condition(int iterations,Boundary motion);
    double normalVelocity(int index)const; // measured, positive out of gas
    // Pressure in Pa at the last substep. Force and moment are interval averages.
    Report advance(V inlet,double rho,double dt,V about={},int iterations=16);
    Report advance(V inlet,double rho,double dt,V about,int iterations,Skin skin);
    double wallLeak()const;
    double divergenceRms()const;
    int solidCount()const{return obstacles;}
    // Keep the same physical extent, doubling or halving every grid axis.
    // Restriction rejects mixed fluid / solid blocks.
    FlowBox resampled(bool finer)const;
private:
    friend class FlowPatch;
    struct Peer {FlowPatch& patch;FlowBox& outer;};
    V centre{};
    using Face=std::array<float,3>;
    std::array<int,3> dim,stride;
    double dx,pa{},lastDt{};
    Execution execution;
    std::shared_ptr<PressureSolver> solver;
    void mapLayers(void*,void(*)(void*,int,int)noexcept)const;
    Timings cost{};
    PressureSolver::Level level(const std::vector<float>& d,float scale){return {dim,p,rhs,d,scale};}
    V lastWind{};
    // Contiguous x runs per staggered component for the transport kernel.
    std::array<std::vector<float>,3> u,advected;
    std::vector<float> p,rhs,inv,packed;
    std::vector<unsigned char> solid,closed;
    struct Wall {int fluid,axis,sign;V arm;float target{};int owner{};};
    int slot(const Wall& w)const{return w.fluid+(w.sign>0?stride[w.axis]:0);}
    bool prescribed{};
    Boundary wallMotion{};
    V movingAt(const Boundary& motion,V cellCentre,int axis,double direction)const;
    void impose(Boundary motion,Report& stats);
    std::vector<Wall> faces;
    // One record per occupied voxel, including isolated solids. The
    // bit mask identifies axes whose low face has two solid neighbours.
    struct Interior {V at;int index,owner,bits;};
    std::vector<Interior> donors;
    std::array<std::vector<int>,2> parity;
    struct Edits {
        struct Cell {int index;float inverse;unsigned char closed;};
        std::vector<int> changed,ring;
        std::vector<unsigned char> next;
        std::vector<Cell> cells;
        std::vector<Wall> faces;
        std::vector<Interior> donors;
        std::array<std::vector<int>,2> parity;
    } edits;
    struct Targets {
        std::vector<float> normal;
        std::vector<Face> internal;
        bool moving{};
    } targets;
    void prepareWall(const Boundary&,const std::vector<Wall>&,const std::vector<Interior>&,bool checkAll);
    void commitWall(const Boundary&,Report&);
    bool prepareLocal(std::span<const unsigned char>,const Boundary&,Transfer&);
    void rebuildLocal();
    void commitLocal(const Boundary&,const Transfer&);
    int obstacles{};
    int cell(int i,int j,int k)const{return (i+1)+(j+1)*stride[1]+(k+1)*stride[2];}
    int address(V pos)const;
    float interpolate(float x,float y,float z,int axis)const;
    double tendencies(const Face& wind,double relaxation);
    struct WindScratch {
        // A directory of hints, validated against the current sample key.
        // This avoids clearing three full arrays for sparse wall changes.
        std::vector<std::uint32_t> slot,wall,mac;
        std::vector<V> shear,sum,normal;
        struct Contact {
            struct Pair {std::uint32_t index[2];double slip;};
            Pair pair[2];
            double speed,factor;
        };
        std::vector<Contact> contacts;
        std::vector<float> velocity;
    } scratch;
    struct SampleMap {
        std::span<const std::uint32_t> slot;
        std::span<const float> speed;
        std::span<float> tendency;
    };
    double traction(Skin,double rho,V about,Report&,const SampleMap* samples=nullptr);
    bool residentStep(Report&,Peer*,Skin,double,double,V,int,const Face&,double);
    static void blend(Report&,const Report&,const Report&,double,int,double);
    void pressureLoads(Report&,V,std::span<V>,double,double,std::span<const float> values={})const;
    Transfer remapImpl(std::span<const unsigned char>,int,Field,Peer*);
    Report advanceImpl(V inlet,double rho,double dt,V about,int iterations,Skin skin,Peer*);
    void transport(double span,const Face& ambient);
    void relax(int iterations,const float* diagonal);
    void correct();
    Report project(double dt,double rho,V about,int iterations,const float* targetDivergence=nullptr,
                   std::span<V> loads={},double weight=1.,Peer* peer=nullptr);
    static Face checked(V velocity);
};
}
