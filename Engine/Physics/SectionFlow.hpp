#pragma once
#include "Physics/PanelSystem.hpp"
#include <numbers>
#include <span>

namespace ge::physics {
// Steady incompressible potential flow in the chord plane. Piecewise
// constant sources and one vortex strength per lifting contour (Hess-Smith).
class SectionFlow {
public:
    struct Point {
        double x{},y{}; // downstream and up, metres
        Point operator+(Point b)const{return {x+b.x,y+b.y};}
        Point operator-(Point b)const{return {x-b.x,y-b.y};}
        Point operator*(double k)const{return {x*k,y*k};}
        Point left()const{return {-y,x};}
        double dot(Point b)const{return x*b.x+y*b.y;}
        double cross(Point b)const{return x*b.y-y*b.x;}
        double length()const{return std::sqrt(dot(*this));}
    };
    // Closed implicitly. For lifting sections vertex zero must be the
    // trailing edge. The adjacent two panels form the Kutta pair.
    struct Body {std::vector<Point> points;bool lifting=true;};
    struct Face {
        Point a,b,tangent,normal;
        double length{},source{},vortex{},speed{},cp{};
        int body{};
        Point mid()const{return (a+b)*.5;}
    };
    struct Part {
        int start{},end{},column=-1;
        double lift{},drag{},circulation{},flux{},perimeter{};
    };
    struct Field {
        Point free;
        double speed{},density{},lift{},drag{},normalError{},kuttaError{};
        std::vector<Face> faces;
        std::vector<Part> parts;
        // Points strictly outside the contours. Use Face::speed on a wall.
        Point velocity(Point p)const{
            Point v=free;
            for(auto& f:faces){
                auto h=sourceAt(f,p);
                v=v+h*f.source+h.left()*f.vortex;
            }
            return v;
        }
        bool inside(Point p)const{
            bool odd=false;
            for(auto& f:faces)if(ray(p,f.a,f.b))odd=!odd;
            return odd;
        }
    };
private:
    static void require(bool v){if(!v)throw std::invalid_argument("invalid section geometry or flow");}
    static bool ray(Point p,Point a,Point b){
        return (a.y>p.y)!=(b.y>p.y)&&p.x<a.x+(p.y-a.y)*(b.x-a.x)/(b.y-a.y);
    }
    static Point sourceAt(const Face& face,Point p){
        // Exact log-radius and angle integrals in the panel frame.
        const Point a=p-face.a,b=p-face.b;
        double r=a.dot(a),s=b.dot(b);
        require(r>0&&s>0);
        constexpr double factor=.5/std::numbers::pi;
        return face.tangent*(.5*factor*std::log(r/s))+
               face.tangent.left()*(factor*std::atan2(a.cross(b),a.dot(b)));
    }
    static bool intersects(Point a,Point b,Point c,Point d){
        auto split=[](double a0,double a1,double b0,double b1){
            return std::max(std::min(a0,a1),std::min(b0,b1))>std::min(std::max(a0,a1),std::max(b0,b1));};
        if(split(a.x,b.x,c.x,d.x)||split(a.y,b.y,c.y,d.y))return false;
        return (b-a).cross(c-a)*(b-a).cross(d-a)<=0.&&(d-c).cross(a-c)*(d-c).cross(b-c)<=0.;
    }
public:
    static double distance(Point p,Point a,Point b){
        const auto u=b-a;
        const auto den=u.dot(u);
        return (p-(a+u*(den>0.?std::clamp((p-a).dot(u)/den,0.,1.):0.))).length();
    }
    // Minimum distance of disjoint segments, including edge crossings.
    static double gap(Point a,Point b,Point c,Point d){
        if(intersects(a,b,c,d))return 0.;
        return std::min({distance(a,c,d),distance(b,c,d),distance(c,a,b),distance(d,a,b)});
    }
    static Field solve(std::span<const Body> bodies,double speed,double rho,double alpha){
        require(speed>0&&rho>0&&std::isfinite(speed+rho)&&std::isfinite(alpha)&&!bodies.empty());
        Field result;
        result.free={speed*std::cos(alpha),speed*std::sin(alpha)};
        result.speed=speed;result.density=rho;
        auto& parts=result.parts;auto& faces=result.faces;
        for(auto& body:bodies){
            auto& p=body.points;
            require(p.size()>=3&&p.size()+faces.size()<=1536);
            int n=int(p.size());
            double twice=0.;
            for(int i=0;i<n;++i)twice+=(p[i]-p[0]).cross(p[(i+1)%n]-p[0]);
            require(std::isfinite(twice)&&std::abs(twice)>1.e-14);
            Part part;part.start=int(faces.size());
            for(int i=0;i<n;++i){
                // Visit counterclockwise, keeping the trailing edge fixed.
                Point a=p[twice>0.?i:(n-i)%n],b=p[twice>0.?(i+1)%n:n-i-1];
                double len=(b-a).length();
                require(len>1.e-10&&std::isfinite(len));
                Point tangent=(b-a)*(1./len);
                Face f{};f.a=a;f.b=b;f.tangent=tangent;f.normal=tangent.left()*-1.;
                f.length=len;f.body=int(parts.size());part.perimeter+=len;
                faces.push_back(f);
            }
            part.end=int(faces.size());
            parts.push_back(part);
        }
        int N=int(faces.size()),m=N;
        for(size_t i=0;i<parts.size();++i){
            auto& part=parts[i];
            if(bodies[i].lifting)part.column=m++;
            for(int j=part.start;j<part.end;++j){
                auto& a=faces[j];auto& b=faces[j+1==part.end?part.start:j+1];
                require(a.tangent.dot(b.tangent)>-1.+1.e-12);
                for(int k=0;k<j;++k){
                    if(k>=part.start&&(j==k+1||(j+1==part.end&&k==part.start)))continue;
                    auto& c=faces[k];require(!intersects(a.a,a.b,c.a,c.b));
                }
            }
            for(auto& other:parts){
                if(other.start==part.start)continue;
                bool inner=false;
                for(int k=other.start;k<other.end;++k)
                    if(ray(faces[part.start].a,faces[k].a,faces[k].b))inner=!inner;
                require(!inner);
            }
        }
        require(m<=1536);
        std::vector<double> A(m*m),rhs(m);
        for(int i=0;i<N;++i){
            auto& f=faces[i];auto& own=parts[f.body];
            int row=(i==own.start||i+1==own.end)?own.column:-1;
            rhs[i]=-result.free.dot(f.normal);
            if(row>=0)rhs[row]-=result.free.dot(f.tangent);
            for(int j=0;j<N;++j){
                auto& g=faces[j];int col=parts[g.body].column;
                auto h=i==j?f.normal*.5:sourceAt(g,f.mid());
                A[i*m+j]=h.dot(f.normal);
                if(col>=0)A[i*m+col]+=h.left().dot(f.normal);
                if(row>=0){
                    A[row*m+j]+=h.dot(f.tangent);
                    if(col>=0)A[row*m+col]+=h.left().dot(f.tangent);
                }
            }
        }
        auto strengths=panel::solveDense(std::move(A),std::move(rhs));
        for(int j=0;j<N;++j){
            auto& g=faces[j];int col=parts[g.body].column;
            g.source=strengths[j];g.vortex=col<0?0.:strengths[col];
        }
        // Re-evaluate both boundary conditions independently of the matrix.
        const auto stream=result.free*(1./speed);
        for(int i=0;i<N;++i){
            auto& f=faces[i];
            Point v=result.free;
            for(int j=0;j<N;++j){
                auto& g=faces[j];auto h=i==j?f.normal*.5:sourceAt(g,f.mid());
                v=v+h*g.source+h.left()*g.vortex;
            }
            result.normalError=std::max(result.normalError,std::abs(v.dot(f.normal)));
            f.speed=v.dot(f.tangent);
            f.cp=1.-(f.speed/speed)*(f.speed/speed);
            auto pressure=f.normal*(-.5*rho*speed*speed*f.cp*f.length);
            Part& part=parts[f.body];
            part.lift+=pressure.dot(stream.left());
            part.drag+=pressure.dot(stream);
            part.flux+=f.source*f.length;
            part.circulation+=f.vortex*f.length;
        }
        for(auto& p:parts){
            result.lift+=p.lift;result.drag+=p.drag;
            if(p.column>=0)result.kuttaError=std::max(result.kuttaError,
                std::abs(faces[p.start].speed+faces[p.end-1].speed));
        }
        require(std::isfinite(result.lift+result.drag+result.normalError+result.kuttaError));
        return result;
    }
};
}
