#pragma once
#include "Physics/FlowBox.hpp"

namespace ge::physics {
// One floor-aligned 2:1 block per local wind domain. The coarse field is
// kept available for queries and transport stencils. Covered cells have
// no pressure unknowns or wall forces. All obstacles belong to the child.
class FlowPatch {
public:
    using Box=FlowBox;
    using I=std::array<int,3>;
    using V=Box::V;
    struct Region {
        I low{},size{};
        bool operator==(const Region&)const=default;
        int count()const{return size[0]*size[1]*size[2];}
    };
    struct Audit {
        int interfaces{},active{},fineCells{},sweeps{};
        double mismatch{},exteriorBefore{},exteriorAfter{},pressureStep{};
    } audit;
    // Tight, unpadded bounds of the occupied cells in mask coordinates.
    static Region occupied(const Box& coarse,std::span<const unsigned char> body);
    static Region enclose(const Box& coarse,std::span<const unsigned char> body,int pad=4);
    FlowPatch(const Box& coarse,Region area);
    const Box& child()const{return fine;}
    Region region()const{return area;}
    // Preserve identical fine faces in overlapping regions when adapting.
    void seed(const Box& coarse,std::span<const unsigned char> body,const FlowPatch* old=nullptr);
    double condition(Box& coarse,Box::Boundary wall,int iterations);
    Box::Transfer remap(Box& coarse,std::span<const unsigned char> body,int iterations,Box::Field oldLabels);
    Box::Report advance(Box& coarse,V wind,double rho,double dt,V pivot,int iterations,Box::Skin skin);
    double fluxError(const Box& coarse)const;
    struct Seam {int axis,sign;double parent;std::array<double,4> children;};
    Seam sample(const Box& coarse,size_t index)const;
private:
    friend class FlowBox;
    struct Join {
        int axis,sign,outer,normal;
        std::array<int,4> inner;
    };
    struct Child {int c,f;unsigned high;};
    Region area;
    I dimensions;
    Box fine;
    std::vector<Join> seam;
    std::shared_ptr<const PressureSolver::Layout> pressureLinks;
    std::vector<Child> covered;
    std::vector<float> diag,subDiag,original,rhsBase,saved;
    std::vector<int> exterior;
    void check(const Box& coarse)const;
    void clearFaces(std::span<const unsigned char> body)const;
    void halo(const Box& coarse);
    double coarseRate(Box& coarse,const Box::Face& wind,double relaxation);
    void prepareProjection(bool device);
    void solve(Box& coarse,double dt,double rho,int sweeps,bool remapping,float fineScale,PressureSolver::Reduction& work);
    void finish(Box& coarse,bool remapping);
    static float divergence(const Box& grid,int index);
};
}
