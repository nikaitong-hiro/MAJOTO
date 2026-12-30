#include "Math.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>
#if defined(_M_X64) || defined(__SSE2__)
#include <emmintrin.h>
#endif

namespace ge::math {
double length(Vec3 v) { return std::hypot(v.x, v.y, v.z); }
std::optional<Vec3> unit(Vec3 v) {
    const double n = length(v);
    if (!std::isfinite(n) || n <= 1e-12) return std::nullopt;
    return v * (1.0/n);
}
std::optional<Vec3> triangle_normal(Vec3 a, Vec3 b, Vec3 c) { return unit(cross(b-a, c-a)); }
Quaternion Quaternion::axis_angle(Vec3 axis, double radians) {
    auto direction = unit(axis);
    if (!direction || !std::isfinite(radians)) throw std::invalid_argument("Invalid axis or angle");
    return {*direction * std::sin(radians/2), std::cos(radians/2)};
}
Quaternion Quaternion::slerp(Quaternion a,Quaternion b,double t){
    if(!(t>=0 && t<=1)) throw std::invalid_argument("invalid rotation blend");
    auto c=dot(a.v_,b.v_)+a.w_*b.w_;
    if(c<0){b.v_=b.v_*(-1);b.w_=-b.w_;c=-c;}
    double left=1-t,right=t;
    if(c<.9995){
        double angle=std::acos(c),denom=std::sin(angle);
        left=std::sin(left*angle)/denom;right=std::sin(right*angle)/denom;
    }
    Vec3 v=a.v_*left+b.v_*right;
    double w=a.w_*left+b.w_*right,inv=1/std::sqrt(dot(v,v)+w*w);
    return {v*inv,w*inv};
}
Vec3 Quaternion::rotate(Vec3 point) const {
    const Vec3 t = cross(v_, point) * 2;
    return point + t*w_ + cross(v_, t);
}
Mat4 Mat4::identity() {
    Mat4 out;
    for (int i=0; i<4; ++i) out.m[i][i] = 1;
    return out;
}
Mat4 Mat4::translation(Vec3 d) {
    Mat4 out = identity();
    out.m[0][3] = d.x; out.m[1][3] = d.y; out.m[2][3] = d.z;
    return out;
}
Mat4 Mat4::scale(Vec3 factors) {
    Mat4 out = identity();
    out.m[0][0] = factors.x; out.m[1][1] = factors.y; out.m[2][2] = factors.z;
    return out;
}
Mat4 Mat4::rotation(Quaternion q) {
    Mat4 out = identity();
    const Vec3 columns[]{q.rotate({1,0,0}), q.rotate({0,1,0}), q.rotate({0,0,1})};
    for (int i=0; i<3; ++i) {
        out.m[0][i] = columns[i].x;
        out.m[1][i] = columns[i].y;
        out.m[2][i] = columns[i].z;
    }
    return out;
}
Mat4 Mat4::perspective(double fov, double aspect, double n, double f) {
    if (!(fov > 0 && fov < std::numbers::pi && aspect > 0 && n > 0 && n < f)
        || !std::isfinite(aspect) || !std::isfinite(f))
        throw std::invalid_argument("Invalid perspective frustum");
    Mat4 out;
    out.m[1][1] = 1.0 / std::tan(fov / 2);
    out.m[0][0] = out.m[1][1] / aspect;
    out.m[2][2] = f / (n-f);
    out.m[2][3] = n * out.m[2][2];
    out.m[3][2] = -1; // Direct3D depth [0,1].
    return out;
}
Mat4 Mat4::operator*(const Mat4& b) const {
    Mat4 out;
#if defined(_M_X64) || defined(__SSE2__)
    for (int r=0; r<4; ++r) {
        for (int c=0; c<4; c+=2) {
            auto sum = _mm_setzero_pd();
            for (int k=0; k<4; ++k)
                sum = _mm_add_pd(sum, _mm_mul_pd(_mm_set1_pd(m[r][k]), _mm_loadu_pd(b.m[k]+c)));
            _mm_storeu_pd(out.m[r]+c, sum);
        }
    }
#else
    for (int r=0; r<4; ++r)
        for (int c=0; c<4; ++c)
            for (int k=0; k<4; ++k) out.m[r][c] += m[r][k]*b.m[k][c];
#endif
    return out;
}
std::optional<Vec3> Mat4::point(Vec3 v) const {
    auto row = [&](int i) { return m[i][0]*v.x+m[i][1]*v.y+m[i][2]*v.z+m[i][3]; };
    const double w = row(3);
    if (!std::isfinite(w) || std::abs(w) <= 1e-12) return std::nullopt;
    Vec3 out{row(0)/w, row(1)/w, row(2)/w};
    if (!std::isfinite(out.x) || !std::isfinite(out.y) || !std::isfinite(out.z)) return std::nullopt;
    return out;
}
std::optional<Mat4> Mat4::inverse() const {
    // Gauss-Jordan with partial pivoting, scalar reference path.
    Mat4 a = *this, out = identity();
    for (int i=0; i<4; ++i) {
        int pivot=i;
        for (int r=i+1; r<4; ++r)
            if (std::abs(a.m[r][i]) > std::abs(a.m[pivot][i])) pivot = r;
        std::swap(a.m[i], a.m[pivot]);
        std::swap(out.m[i], out.m[pivot]);
        double d = a.m[i][i];
        if (!std::isfinite(d) || std::abs(d) < 1e-14) return std::nullopt;
        for (int j=0; j<4; ++j) { a.m[i][j] /= d; out.m[i][j] /= d; }
        for (int r=0; r<4; ++r) {
            if (i == r) continue;
            double t = a.m[r][i];
            for (int j=0; j<4; ++j) {
                a.m[r][j] -= t*a.m[i][j];
                out.m[r][j] -= t*out.m[i][j];
            }
        }
    }
    return out;
}
std::optional<Vec3> Mat4::normal(Vec3 v) const {
    auto inv = inverse();
    if (!inv) return std::nullopt;
    auto col = [&](int i) { return v.x*inv->m[0][i]+v.y*inv->m[1][i]+v.z*inv->m[2][i]; };
    return unit({col(0), col(1), col(2)});
}

bool Bounds::overlaps(const Bounds& b) const {
    return min.x<=b.max.x && max.x>=b.min.x && min.y<=b.max.y && max.y>=b.min.y
        && min.z<=b.max.z && max.z>=b.min.z;
}
std::optional<Bounds> Bounds::from_points(std::span<const Vec3> points) {
    if (points.empty()) return std::nullopt;
    Bounds box{points.front(),points.front()};
    for (auto p : points) {
        if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z)) return std::nullopt;
        box.min = {std::min(box.min.x,p.x),std::min(box.min.y,p.y),std::min(box.min.z,p.z)};
        box.max = {std::max(box.max.x,p.x),std::max(box.max.y,p.y),std::max(box.max.z,p.z)};
    }
    return box;
}
void transform_affine(const Mat4& matrix, std::span<Vec3> points) {
    const auto& m = matrix.m;
    if (m[3][0]!=0 || m[3][1]!=0 || m[3][2]!=0 || m[3][3]!=1)
        throw std::invalid_argument("Expected an affine transform");
    std::size_t i=0;
#if defined(_M_X64) || defined(__SSE2__)
    for (; i+1<points.size(); i+=2) {
        auto& a = points[i];
        auto& b = points[i+1];
        const auto x = _mm_set_pd(b.x,a.x), y = _mm_set_pd(b.y,a.y), z = _mm_set_pd(b.z,a.z);
        auto row = [&](int r, double& left, double& right) {
            auto v = _mm_mul_pd(x,_mm_set1_pd(m[r][0]));
            v = _mm_add_pd(v, _mm_mul_pd(y,_mm_set1_pd(m[r][1])));
            v = _mm_add_pd(v, _mm_mul_pd(z,_mm_set1_pd(m[r][2])));
            v = _mm_add_pd(v, _mm_set1_pd(m[r][3]));
            _mm_storel_pd(&left,v);
            _mm_storeh_pd(&right,v);
        };
        row(0,a.x,b.x); row(1,a.y,b.y); row(2,a.z,b.z);
    }
#endif
    for (;i<points.size();++i) points[i] = matrix.point(points[i]).value();
}
WorldPosition WorldPosition::moved(Vec3 delta) const {
    WorldPosition out = *this;
    auto shift = [](std::int64_t& index, double value) {
        double integral = std::floor(value/cell_size);
        if (!(integral >= -0x1p63 && integral < 0x1p63)) throw std::overflow_error("Invalid displacement");
        auto step = static_cast<std::int64_t>(integral);
        using Limits = std::numeric_limits<std::int64_t>;
        if ((step>0 && index>Limits::max()-step) || (step<0 && index<Limits::min()-step))
            throw std::overflow_error("World cell overflow");
        index += step;
        double local_value = value - integral * cell_size;
        return std::clamp(local_value, 0.0, std::nextafter(cell_size, 0.0));
    };
    const Vec3 p = local+delta;
    out.local = {shift(out.cell[0],p.x), shift(out.cell[1],p.y), shift(out.cell[2],p.z)};
    return out;
}
Vec3 WorldPosition::relative_to(const WorldPosition& origin) const {
    // Subtract cells before conversion, even beyond double's exact integer range.
    auto axis = [&](int i) {
        auto a = cell[i], b = origin.cell[i];
        auto ua = static_cast<std::uint64_t>(a), ub = static_cast<std::uint64_t>(b);
        return (a>=b ? static_cast<double>(ua-ub) : -static_cast<double>(ub-ua))*cell_size;
    };
    return Vec3{axis(0),axis(1),axis(2)} + (local-origin.local);
}
} // namespace ge::math
