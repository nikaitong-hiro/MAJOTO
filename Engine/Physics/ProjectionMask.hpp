#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <vector>

namespace ge::physics {
// Offline, double-sided orthographic silhouette. Coverage is a union across all
// submitted triangles, including back faces and disconnected pieces.
class ProjectionMask {
    int width,height;
    double x0,y0,step;
    std::vector<unsigned char> bits;
    static int edge(double v){return int(std::ceil(v-.5));}
public:
    using Point=std::array<double,2>;
    ProjectionMask(int w,int h,double x,double y,double spacing):
        width(w),height(h),x0(x),y0(y),step(spacing){
        if(w<1||h<1||w>16384||h>16384||!(spacing>0.)||!std::isfinite(x+y+spacing))
            throw std::invalid_argument("invalid projection bounds");
        bits.resize(size_t(w)*h);
    }
    void add(Point a,Point b,Point c){
        Point p[]{a,b,c};
        for(auto& xy:p){
            xy[0]=(xy[0]-x0)/step;xy[1]=(xy[1]-y0)/step;
            if(!(xy[0]>=0&&xy[0]<=width&&xy[1]>=0&&xy[1]<=height))
                throw std::out_of_range("mesh outside projection volume");
        }
        const int first=edge(std::min({p[0][1],p[1][1],p[2][1]}));
        const int end=edge(std::max({p[0][1],p[1][1],p[2][1]}));
        for(int j=first;j<end;++j){
            double y=j+.5,left=width,right=0.;
            for(int i=0;i<3;++i){
                auto u=p[i],v=p[(i+1)%3];
                if((u[1]>y)==(v[1]>y))continue;
                double x=std::lerp(u[0],v[0],(y-u[1])/(v[1]-u[1]));
                left=std::min(left,x);right=std::max(right,x);
            }
            if(right>left)std::fill(bits.begin()+j*width+edge(left),bits.begin()+j*width+edge(right),static_cast<unsigned char>(1));
        }
    }
    template<class F>void occupied(F emit)const{
        for(int y=0;y<height;++y)for(int x=0;x<width;++x)
            if(bits[y*width+x])emit(x0+(x+.5)*step,y0+(y+.5)*step,step*step);
    }
};
}
