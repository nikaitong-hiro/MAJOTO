// Spalding wall model for a sampled tangential speed U at distance y.
// Solve u+ * y+(u+) = U*y/nu for the monotone positive root. Cache the
// dimensionless multiplier to avoid exponentials at every wall and substep.
namespace {
double spaldingMultiplier(double re){
    constexpr double k=.41,E=9.8;
    double lo=0.,hi=std::min(96.,std::sqrt(re));
    for(int i=0;i<51;i++){
        const double u=(lo+hi)*.5,x=k*u;
        const double remainder=std::expm1(x)-x-.5*x*x-x*x*x/6.;
        if(u*(u+remainder/E)<re)lo=u;else hi=u;
    }
    return re/(hi*hi);
}
double shearFactor(double re){
    if(re<1./4096.)return 1.;
    constexpr int bins=128,octaves=56;
    static const auto map=[]{
        std::array<double,bins*octaves+1> t{};
        for(size_t i=0;i<t.size();++i)t[i]=spaldingMultiplier(std::exp2(double(i)/bins-12.));
        return t;
    }();
    const double key=(std::log2(re)+12.)*bins;
    const size_t index=std::min(size_t(key),map.size()-2);
    return std::lerp(map[index],map[index+1],key-double(index));
}
constexpr FlowBox::V direction[]={{1,0,0},{0,1,0},{0,0,1}};
}
double FlowBox::friction(double slip,double distance,double rho,double mu){
    if(!(slip>=0.&&slip<=1.e4&&distance>=1.e-6&&distance<=100.&&rho>0.&&rho<=10.&&mu>=1.e-9&&mu<=1.))
        throw std::invalid_argument("wall law input");
    const double re=slip*distance*rho/mu;
    if(re>=std::exp2(44.))throw std::invalid_argument("wall Reynolds range");
    return mu/distance*shearFactor(re);
}
FlowBox::FaceInfo FlowBox::wall(int index)const{
    const auto& w=faces.at(size_t(index));
    const auto n=direction[w.axis]*double(w.sign);
    return {w.arm+n*(.5*dx),n};
}

// Gather the two MAC samples for each tangent. The transpose scatter puts
// the opposite reaction back into the very same free degrees of freedom.
// A blocked edge cannot absorb an impulse on behalf of a different wall.
// Ground faces are excluded by mask(), which gives a slip test floor.
double FlowBox::traction(Skin skin,double rho,V about,Report& report,const SampleMap* samples){
    auto velocity=[&](int a,int q){return samples?samples->speed[samples->slot[a*p.size()+q]]:u[a][q];};
    double maxRate=0.;
    const double y=dx*.5,area=dx*dx;
    for(size_t i=0;i<faces.size();++i){
        if(!skin.faceForce.empty())skin.faceForce[i]={};
        const Wall& w=faces[i];
        const auto surfaceVelocity=skin.velocity.empty()?V{}:skin.velocity[i];
        const double wallSpeed[]{surfaceVelocity.x,surfaceVelocity.y,surfaceVelocity.z};
        const auto info=wall(int(i));
        const V arm=info.centre-about;
        struct Pair {int axis,id[2]{},n{};double slip{},air{};};
        Pair pair[2]{};
        for(int j=0;j<2;j++){
            auto& s=pair[j];
            const int a=s.axis=(w.axis+j+1)%3;
            for(int q:{w.fluid,w.fluid+stride[a]})if(!(closed[q]&(1<<a))){
                s.id[s.n++]=q;s.air+=velocity(a,q);
            }
            if(s.n){
                s.air/=s.n;
                s.slip=s.air-wallSpeed[a];
            }
        }
        if(wallSpeed[pair[0].axis]||wallSpeed[pair[1].axis])report.movingFaces++;
        double speed=std::sqrt(pair[0].slip*pair[0].slip+pair[1].slip*pair[1].slip);
        if(speed==0.)continue;
        const double b=friction(speed,y,rho,skin.mu);
        maxRate=std::max(maxRate,b/(rho*dx));
        const double tau=b*speed;
        report.frictionPeakPa=std::max(report.frictionPeakPa,tau);
        report.maxYplus=std::max(report.maxYplus,y*std::sqrt(tau*rho)/skin.mu);
        for(const auto& s:pair)if(s.n){
            const int a=s.axis;
            const double f=b*area*s.slip;
            const V load=direction[a]*f;
            if(!skin.faceForce.empty())skin.faceForce[i]=skin.faceForce[i]+load;
            report.shear=report.shear+load;
            report.shearMoment=report.shearMoment+math::cross(arm,load);
            report.dissipatedW+=f*s.slip;
            report.surfaceW+=f*wallSpeed[a];
            for(int j=0;j<s.n;j++){
                const int q=s.id[j];
                const double reaction=-f/s.n;
                // tendencies() stores dx times the acceleration, per unit mass.
                float& derivative=samples?samples->tendency[samples->slot[a*p.size()+q]]:advected[a][q];
                derivative+=float(reaction/(rho*area));
                report.fluidW+=reaction*velocity(a,q);
                const auto force=direction[a]*reaction;
                report.fluidShear=report.fluidShear+force;
                report.fluidShearMoment=report.fluidShearMoment+math::cross(arm,force);
            }
        }
    }
    // Each MAC degree of freedom meets at most four tangential faces in
    // each adjoining cell. This bound is added to the transport rate.
    return 8.*maxRate;
}
