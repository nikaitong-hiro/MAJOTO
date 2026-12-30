#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <span>

namespace ge::math {
// SI units. Right-handed, +Y up, camera looking along -Z. Angles in radians.
struct Vec3 {
    double x{}, y{}, z{};
    constexpr Vec3 operator+(Vec3 r) const { return {x+r.x, y+r.y, z+r.z}; }
    constexpr Vec3 operator-(Vec3 r) const { return {x-r.x, y-r.y, z-r.z}; }
    constexpr Vec3 operator*(double k) const { return {x*k, y*k, z*k}; }
    constexpr bool operator==(const Vec3&) const = default;
};
constexpr double dot(Vec3 a, Vec3 b) { return a.x*b.x + a.y*b.y + a.z*b.z; }
constexpr Vec3 cross(Vec3 a, Vec3 b) {
    return {a.y*b.z-a.z*b.y, a.z*b.x-a.x*b.z, a.x*b.y-a.y*b.x};
}
double length(Vec3 v);
std::optional<Vec3> unit(Vec3 v);
std::optional<Vec3> triangle_normal(Vec3 a, Vec3 b, Vec3 c);

class Quaternion {
    Vec3 v_;
    double w_;
    Quaternion(Vec3 v, double w) : v_(v), w_(w) {}
public:
    static Quaternion axis_angle(Vec3 axis, double radians);
    static Quaternion slerp(Quaternion a,Quaternion b,double t);
    [[nodiscard]] Vec3 rotate(Vec3 point) const;
    [[nodiscard]] Quaternion inverse() const { return {v_ * -1, w_}; }
};

// Row-major storage, column-vector multiplication. A*B applies B first.
struct Mat4 {
    double m[4][4]{};
    static Mat4 identity();
    static Mat4 translation(Vec3 delta);
    static Mat4 scale(Vec3 factors);
    static Mat4 rotation(Quaternion q);
    static Mat4 perspective(double vertical_fov, double aspect, double near_z, double far_z);
    Mat4 operator*(const Mat4& other) const;
    [[nodiscard]] std::optional<Mat4> inverse() const;
    [[nodiscard]] std::optional<Vec3> point(Vec3 v) const;
    [[nodiscard]] std::optional<Vec3> normal(Vec3 v) const;
};

struct Bounds {
    Vec3 min, max;
    [[nodiscard]] bool overlaps(const Bounds& b) const;
    static std::optional<Bounds> from_points(std::span<const Vec3> points);
};
// Affine matrices only. Transform in place; an empty batch is valid.
void transform_affine(const Mat4& matrix, std::span<Vec3> points);

// Canonical local coordinates are in [0, cell_size). Cell indices remain exact.
struct WorldPosition {
    static constexpr double cell_size = 1024.0;
    std::array<std::int64_t, 3> cell{};
    Vec3 local{};
    [[nodiscard]] WorldPosition moved(Vec3 delta) const;
    [[nodiscard]] Vec3 relative_to(const WorldPosition& origin) const;
};
} // namespace ge::math
