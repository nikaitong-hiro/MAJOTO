#pragma once
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <vector>

namespace ge::physics::panel {
// Partial pivoting, double precision. Keep the original influence
// coefficients for an independent no-through-flow residual.
inline std::vector<double> solveDense(std::vector<double> a,std::vector<double> b){
    const int n=int(b.size());
    auto require=[](bool ok){if(!ok)throw std::invalid_argument("invalid or singular panel system");};
    require(n>0&&n<=1536&&a.size()==std::size_t(n*n));
    double scale=0;
    for(double x:a)scale=std::max(scale,std::abs(x));
    for(int i=0;i<n;++i){
        int pivot=i;
        for(int k=i+1;k<n;++k)if(std::abs(a[k*n+i])>std::abs(a[pivot*n+i]))pivot=k;
        require(std::abs(a[pivot*n+i])>1.e-12*scale);
        if(i!=pivot){
            std::swap(b[i],b[pivot]);
            for(int j=i;j<n;++j)std::swap(a[i*n+j],a[pivot*n+j]);
        }
        const auto* row=a.data()+n*i;
        for(int k=i+1;k<n;++k){
            auto* dst=a.data()+n*k;
            const double q=dst[i]/row[i];
            for(int j=i+1;j<n;++j)dst[j]-=q*row[j];
            b[k]-=q*b[i];
        }
    }
    for(int i=n-1;i>=0;--i){
        for(int j=i+1;j<n;++j)b[i]-=a[i*n+j]*b[j];
        b[i]/=a[i*n+i];
        require(std::isfinite(b[i]));
    }
    return b;
}
}
