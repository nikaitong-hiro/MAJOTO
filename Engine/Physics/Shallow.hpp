#pragma once
#include <array>
#include <cstddef>
#include <vector>

namespace ge::physics::water {
// h and s are equivalent thicknesses of water and mobile sediment.
// qx and qz are depth integrated volume fluxes (m^2/s).
struct Column {
    double h{},qx{},qz{},s{},bed{};
    bool operator==(const Column&) const=default;
};
struct Balance {
    double gate{},seam{},external_x{},external_z{},removed{},settled{};
    double gate_sediment{},seam_sediment{};
    bool operator==(const Balance&) const=default;
};
struct Frame {
    std::array<double,3> volume{};
    std::array<double,3> soil{};
    double qx{},qz{},bed{},s{},minimum=1.e9,area{},depth{},level{},bypass{},scour{};
    double total() const{return volume[0]+volume[1]+volume[2];}
};
// x and z are advected impulses in N s. Bed pressure and solid-wall
// reactions are external sources, accounted for separately in Balance.
struct Flux {
    double volume{},soil{},x{},z{};
};
struct Exchange {
    Flux upstreamLoss{},downstreamGain{};
    void inspect(const Column& a,const Column& b,const Column& left,const Column& right,
                 double bedSource,double area);
};
struct Audit { Exchange gate,seam; };
struct Boundary {
    bool dam=false,breach=false,friction=false,erosion=false;
    double open=0;
    bool externalBed=false; // defer dry deposits until the deformable surface accepts them
};
class Grid {
    int nx_{},nz_{};
    double dx_{};
    std::vector<Column> cells_,stage_;
public:
    Grid(int x,int z,double spacing);
    int nx() const{return nx_;}
    int nz() const{return nz_;}
    double dx() const{return dx_;}
    double area() const{return dx_*dx_;}
    double x(int i) const{return (i+.5)*dx_;}
    double z(int j) const{return (j+.5-.5*nz_)*dx_;}
    const Column& at(int i,int j) const{return cells_[std::size_t(j)*nx_+i];}
    Column& at(int i,int j){return cells_[std::size_t(j)*nx_+i];}
    const std::vector<Column>& cells() const{return cells_;}
    const Column& sample(double x,double z) const;
    Column& sample(double x,double z);
    std::size_t bytes() const{return sizeof(Column)*(cells_.capacity()+stage_.capacity());}
    double step(double dt,const Boundary& bc,Balance& sums,Audit* audit=nullptr);
    Grid convert(bool finer) const;
    Frame measure() const;
};
double reference_bed(double x,double z,bool diversion);
Grid channel(bool precision,bool diversion);
}
