#include "Logic/Numerics.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
namespace ge::num {
namespace {
bool finite(double x){return std::isfinite(x);}
bool good(Unit u){
    auto exponent=[](int a){return a>=-32 && a<=32;};
    return exponent(u.m)&&exponent(u.kg)&&exponent(u.s)&&exponent(u.K)&&finite(u.scale)&&u.scale>0;
}
Unit times(Unit a,Unit b,int sign=1){
    return {a.m+sign*b.m,a.kg+sign*b.kg,a.s+sign*b.s,a.K+sign*b.K};
}
Result fail(std::string reason){return {{},0,std::move(reason)};}
bool shape(unsigned r,unsigned c){return r && c && r<=4096 && c<=4096 && r*c<=1048576;}
void accumulate(double& sum,double& correction,double delta){
    const double y=delta-correction,t=sum+y;
    correction=(t-sum)-y;
    sum=t;
}
}
bool Matrix::valid()const{
    return shape(rows,cols)&&data.size()==rows*cols&&std::all_of(data.begin(),data.end(),finite);
}
Result multiply(const Matrix& a,const Matrix& b){
    if(!a.valid()||!b.valid()||a.cols!=b.rows||!shape(a.rows,b.cols))return fail("incompatible matrix shape or entries");
    Matrix c{a.rows,b.cols,std::vector<double>(a.rows*b.cols)};
    for(unsigned i=0;i<a.rows;++i)for(unsigned k=0;k<a.cols;++k)for(unsigned j=0;j<b.cols;++j)
        c.data[i*b.cols+j]+=a.data[i*a.cols+k]*b.data[k*b.cols+j];
    if(!c.valid())return fail("matrix overflow");
    return {std::move(c),0,{}};
}
Result solve(const Matrix& a,const Matrix& b,double tolerance){
    if(!a.valid()||!b.valid()||a.cols!=a.rows||b.rows!=a.rows||!finite(tolerance)||tolerance<0)
        return fail("invalid system or tolerance");
    const unsigned n=a.rows,m=b.cols;
    auto u=a.data;
    Matrix x=b;
    std::vector<double> scale(n);
    for(unsigned i=0;i<n;++i)for(unsigned j=0;j<n;++j)scale[i]=std::max(scale[i],std::abs(u[i*n+j]));
    for(unsigned k=0;k<n;++k){
        unsigned p=k;
        double best=0;
        for(unsigned i=k;i<n;++i)if(scale[i]){
            const double ratio=std::abs(u[i*n+k])/scale[i];
            if(ratio>best){p=i;best=ratio;}
        }
        if(best<=n*std::numeric_limits<double>::epsilon())return fail("singular pivot "+std::to_string(k));
        std::swap(scale[k],scale[p]);
        for(unsigned j=k;j<n;++j)std::swap(u[k*n+j],u[p*n+j]);
        for(unsigned j=0;j<m;++j)std::swap(x.data[k*m+j],x.data[p*m+j]);
        for(unsigned i=k+1;i<n;++i){
            const double factor=u[i*n+k]/u[k*n+k];
            for(unsigned j=k+1;j<n;++j)u[i*n+j]-=factor*u[k*n+j];
            for(unsigned j=0;j<m;++j)x.data[i*m+j]-=factor*x.data[k*m+j];
        }
    }
    for(unsigned i=n;i-->0;)for(unsigned j=0;j<m;++j){
        auto& v=x.data[i*m+j];
        for(unsigned k=i+1;k<n;++k)v-=u[i*n+k]*x.data[k*m+j];
        v/=u[i*n+i];
    }
    auto check=multiply(a,x);
    if(!check)return check;
    double error=0;
    for(size_t i=0;i<b.data.size();++i)error=std::max(error,std::abs(check.value.data[i]-b.data[i]));
    if(error>tolerance)return fail("residual above tolerance");
    return {std::move(x),error,{}};
}
Result integrate(const Rate& f,double t,double dt,double y,double drive,double tolerance,unsigned limit){
    if(!f||!finite(t)||!finite(dt)||dt<=0||!finite(t+dt)||!finite(y)||!finite(drive)||
        !finite(tolerance)||tolerance<0||!limit||limit>16)return fail("invalid ODE input");
    auto integrateN=[&](unsigned count){
        double v=y,h=dt/count;
        for(unsigned i=0;i<count;++i){
            const double at=t+i*h,a=f(at,v,drive),b=f(at+h/2,v+a*h/2,drive),
                c=f(at+h/2,v+b*h/2,drive),d=f(at+h,v+c*h,drive);
            v+=h*(a+2*b+2*c+d)/6;
            if(!finite(v))throw std::domain_error("invalid ODE derivative");
        }
        return v;
    };
    try{
        double coarse=integrateN(1);
        for(unsigned j=1;j<=limit;++j){
            const double fine=integrateN(1u<<j),error=std::abs(fine-coarse)/15;
            if(error<=tolerance)return {{1,1,{fine}},error,{}};
            coarse=fine;
        }
    }catch(const std::exception& e){return fail(e.what());}
    return fail("step refinement did not converge");
}
bool Span::valid()const{
    return finite(peak)&&run<=longest&&longest<=total&&total<=tick&&
        (total?(first&&first<=tick-total+1&&longest):!first);
}
bool Span::sample(uint64_t step,double value,double threshold,bool inclusive){
    if(!step||step!=tick+1||!finite(value)||!finite(threshold))return false;
    peak=tick?std::max(peak,value):value;
    tick=step;
    if(value>threshold||(inclusive&&value==threshold)){
        if(!first)first=tick;
        ++total;++run;longest=std::max(longest,run);
    }else run=0;
    return true;
}
Graph::Graph(uint64_t version,double dt,std::vector<Node> nodes)
    :nodes_(std::move(nodes)),state_{version,0,dt,std::vector<Cell>(nodes_.size())}{
    invalid_=validate();
    for(size_t i=0;i<nodes_.size();++i)state_.cells[i].x=nodes_[i].initial;
    scratch_=state_;
}
Diagnostic Graph::validate()const{
    if(!state_.revision||!finite(state_.dt)||state_.dt<=0||nodes_.empty())return {"graph","clock","invalid revision, dt or topology"};
    for(Port i=0;i<nodes_.size();++i){
        const auto& n=nodes_[i];
        if(n.name.empty()||!good(n.unit)||!finite(n.initial))return {n.name,"output","invalid unit or initial value"};
        if(n.op<Op::input||n.op>Op::component)return {n.name,"operation","unknown node"};
        if(n.op==Op::linear&&(!finite(n.tolerance)||n.tolerance<0))return {n.name,"tolerance","invalid residual tolerance"};
        for(auto p:n.in)if(p>=i)return {n.name,std::to_string(p),"missing dependency or cycle"};
        const bool matrix=n.op==Op::linear||n.op==Op::matmul;
        if(matrix&&(!shape(n.rows,n.inner)||!shape(n.inner,n.cols)||!shape(n.rows,n.cols)||
            (n.op==Op::linear&&n.rows!=n.inner)))return {n.name,"shape","invalid matrix dimensions"};
        const auto arity=matrix?n.inner*(n.rows+n.cols):n.op==Op::input?0u:
            (n.op==Op::add||n.op==Op::subtract||n.op==Op::product||n.op==Op::duration)?2u:1u;
        if(n.in.size()!=arity)return {n.name,"input","missing or extra port"};
        if(!arity)continue;
        const auto a=nodes_[n.in.front()].unit,b=nodes_[n.in.back()].unit;
        Unit expected=a;
        switch(n.op){
        case Op::add:case Op::subtract:case Op::duration:
            if(!a.same(b))return {n.name,"1","incompatible units"};
            if(n.op==Op::duration)expected=second;
            break;
        case Op::integral:expected=times(a,second);break;
        case Op::derivative:expected=times(a,second,-1);break;
        case Op::product:expected=times(a,b);break;
        case Op::variance:expected=times(a,a);break;
        case Op::ode:
            if(!n.rate||!n.limit||n.limit>16||!finite(n.tolerance)||n.tolerance<0)return {n.name,"rate","invalid ODE configuration"};
            expected=times(a,second);break;
        case Op::curve:
            if(n.table.empty())return {n.name,"table","empty curve"};
            for(size_t j=0;j<n.table.size();++j){
                const auto [x,y]=n.table[j];
                if(!finite(x)||!finite(y)||(j&&x<=n.table[j-1].first))return {n.name,"table","invalid knot "+std::to_string(j)};
            }
            expected=n.unit;break;
        case Op::linear:case Op::matmul:
            for(size_t j=0;j<arity;++j)if(!nodes_[n.in[j]].unit.same(j<n.rows*n.inner?a:b))
                return {n.name,std::to_string(j),"matrix unit mismatch"};
            expected=n.op==Op::linear?times(b,a,-1):times(a,b);break;
        case Op::component:{
            const auto& src=nodes_[n.in[0]];
            if((src.op!=Op::linear&&src.op!=Op::matmul)||n.component>=src.rows*src.cols)
                return {n.name,"component","invalid matrix port"};
            break;
        }
        default:break;
        }
        if(!n.unit.same(expected))return {n.name,"output","incompatible units"};
    }
    return {};
}
Diagnostic Graph::restore(const State& s){
    if(invalid_)return invalid_;
    if(s.revision!=state_.revision||s.dt!=state_.dt||s.cells.size()!=nodes_.size())return {"graph","state","wrong schema or dt"};
    for(size_t i=0;i<nodes_.size();++i){
        const auto& n=nodes_[i];
        const auto& c=s.cells[i];
        for(double v:{c.x,c.last,c.mean,c.sumSquares,c.correction,c.error})if(!finite(v))return {n.name,"state","nonfinite value"};
        if(!finite(c.x*n.unit.scale)||c.error<0||!c.stats.valid()||c.stats.tick!=(n.op==Op::duration?s.tick:0))return {n.name,"state","invalid statistics"};
        if(n.op==Op::duration&&c.x!=double(c.stats.total)*s.dt/n.unit.scale)return {n.name,"state","time mismatch"};
        if(s.tick&&(n.op==Op::linear||n.op==Op::matmul)&&(!c.values.valid()||c.values.rows!=n.rows||c.values.cols!=n.cols))
            return {n.name,"state","invalid matrix"};
    }
    state_=s;return {};
}
Diagnostic Graph::commit(uint64_t tick,std::span<const Value> input){
    if(invalid_)return invalid_;
    if(!tick||tick!=state_.tick+1)return {"graph","tick","duplicate or skipped step"};
    scratch_=state_;
    const auto dt=state_.dt;
    size_t source=0;
    for(Port i=0;i<nodes_.size();++i){
        const auto& n=nodes_[i];
        auto& c=scratch_.cells[i];
        auto arg=[&](size_t j){const auto p=n.in[j];return scratch_.cells[p].x*nodes_[p].unit.scale;};
        double v=0;
        switch(n.op){
        case Op::input:{
            if(source==input.size())return {n.name,"input","missing sample"};
            const auto q=input[source++];
            if(!good(q.unit)||!n.unit.same(q.unit))return {n.name,"input","unit mismatch"};
            v=q.x*q.unit.scale;break;
        }
        case Op::add:v=arg(0)+arg(1);break;
        case Op::subtract:v=arg(0)-arg(1);break;
        case Op::product:v=arg(0)*arg(1);break;
        case Op::integral:v=c.x*n.unit.scale;accumulate(v,c.correction,arg(0)*dt);break;
        case Op::derivative:v=state_.tick?(arg(0)-c.last)/dt:0;c.last=arg(0);break;
        case Op::mean:case Op::variance:{
            const double delta=arg(0)-c.mean;
            c.mean+=delta/double(tick);
            c.sumSquares+=delta*(arg(0)-c.mean);
            v=n.op==Op::mean?c.mean:c.sumSquares/double(tick);
            break;
        }
        case Op::duration:
            if(!c.stats.sample(tick,arg(0),arg(1),n.inclusive))return {n.name,"threshold","invalid sample"};
            v=double(c.stats.total)*dt;break;
        case Op::curve:{
            const auto x=arg(0);
            auto k=std::lower_bound(n.table.begin(),n.table.end(),x,[](auto& q,double at){return q.first<at;});
            if(k==n.table.end())v=n.table.back().second;
            else if(k==n.table.begin())v=k->second;
            else v=std::lerp(k[-1].second,k->second,(x-k[-1].first)/(k->first-k[-1].first));
            break;
        }
        case Op::ode:{
            auto r=integrate(n.rate,double(state_.tick)*dt,dt,c.x*n.unit.scale,arg(0),n.tolerance,n.limit);
            if(!r)return {n.name,"rate",r.failure};
            v=r.value.data[0];c.error=r.error;break;
        }
        case Op::matmul:case Op::linear:{
            Matrix a{n.rows,n.inner,{}},b{n.inner,n.cols,{}};
            for(size_t j=0;j<n.in.size();++j)(j<n.rows*n.inner?a:b).data.push_back(arg(j));
            auto r=n.op==Op::linear?solve(a,b,n.tolerance):multiply(a,b);
            if(!r)return {n.name,"matrix",r.failure};
            c.values=std::move(r.value);c.error=r.error;v=c.values.data[0];break;
        }
        case Op::component:v=scratch_.cells[n.in[0]].values.data[n.component];break;
        default:return {n.name,"operation","unknown node"};
        }
        c.x=v/n.unit.scale;
        if(!finite(v)||!finite(c.x)||!finite(c.x*n.unit.scale)||!finite(c.sumSquares)||!finite(c.correction))return {n.name,"output","nonfinite result"};
    }
    if(source!=input.size())return {"graph","inputs","extra sample"};
    scratch_.tick=tick;
    std::swap(scratch_,state_);
    return {};
}
Comparison compare(std::span<const Sample> actual,std::span<const Sample> reference,double threshold,double floor){
    if(!finite(floor)||floor<0||!finite(threshold))throw std::invalid_argument("invalid comparison settings");
    for(auto trace:{actual,reference}){
        if(trace.empty())throw std::invalid_argument("missing trace");
        double last=-std::numeric_limits<double>::infinity();
        for(auto q:trace){
            if(!finite(q.t)||!finite(q.x)||q.t<=last)throw std::invalid_argument("bad sample or time order");
            last=q.t;
        }
    }
    Comparison r;
    std::optional<double> arrival,refArrival;
    double peak=0,refPeak=0;
    size_t i=0;
    for(const auto [t,x]:actual){
        if(t<reference.front().t||t>reference.back().t)continue;
        while(reference[i].t<t)++i;
        const auto b=reference[i],a=reference[i?i-1:0];
        const double ref=t==b.t?b.x:std::lerp(a.x,b.x,(t-a.t)/(b.t-a.t)),d=std::abs(x-ref);
        if(x>=threshold&&!arrival)arrival=t;
        if(ref>=threshold&&!refArrival)refArrival=t;
        peak=r.count?std::max(x,peak):x;
        refPeak=r.count?std::max(ref,refPeak):ref;
        ++r.count;
        r.maximum=std::max(d,r.maximum);
        r.rms+=d*d;
        if(std::abs(ref)>floor){
            ++r.relativeCount;r.maxRelative=std::max(d/std::abs(ref),r.maxRelative);
        }
    }
    if(!r.count)throw std::invalid_argument("no overlapping samples");
    r.rms=std::sqrt(r.rms/double(r.count));
    r.peakDelta=peak-refPeak;
    if(arrival&&refArrival)r.arrivalDelta=*arrival-*refArrival;
    return r;
}
Balance budget(std::span<const Value> changes,std::span<const Value> inputs,Value tol){
    if(!good(tol.unit)||!finite(tol.x)||tol.x<0)throw std::invalid_argument("invalid tolerance");
    double sum=0,correction=0;
    auto apply=[&](Value q,double sign){
        if(!good(q.unit)||!q.unit.same(tol.unit)||!finite(q.x))throw std::invalid_argument("invalid budget port");
        accumulate(sum,correction,sign*q.x*q.unit.scale);
    };
    for(auto q:changes)apply(q,1);
    for(auto q:inputs)apply(q,-1);
    sum/=tol.unit.scale;
    if(!finite(sum))throw std::invalid_argument("budget overflow");
    return {sum,std::abs(sum)<=tol.x};
}
}
