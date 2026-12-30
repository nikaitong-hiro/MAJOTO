#include "Test.hpp"
#include "Core/Math.hpp"
#include <cmath>
#include <limits>
#include <numbers>
#include <random>

using namespace ge::math;
namespace {
bool near(Vec3 a, Vec3 b, double eps=1e-9) { return length(a-b)<eps; }
}
TEST(math, degenerate_inputs) {
    CHECK(!unit({}));
    CHECK(!unit({std::numeric_limits<double>::infinity(),1,2}));
    CHECK(!triangle_normal({},{1,1,0},{2,2,0}));
    CHECK(triangle_normal({},{1,0,0},{0,1,0}) == Vec3{0,0,1});
    test::throws<std::invalid_argument>([]{ (void)Quaternion::axis_angle({},1); });
    test::throws<std::invalid_argument>([]{ (void)Mat4::perspective(1,1,10,1); });
    CHECK(!Mat4::scale({1,0,2}).inverse());
}
TEST(math, right_handed_transform) {
    auto q = Quaternion::axis_angle({0,2,0},std::numbers::pi / 2);
    const Vec3 v{1,0,0};
    CHECK(near(q.rotate(v),{0,0,-1}));
    CHECK(near(q.inverse().rotate(q.rotate(v)),v));
    auto model = Mat4::translation({7,2,1}) * Mat4::rotation(q) * Mat4::scale({2,1,0.5});
    CHECK(near(model.point(v).value(),{7,2,-1}));
    CHECK(near(model.inverse()->point(model.point(v).value()).value(),v));
}
TEST(math, normals_under_nonuniform_scale) {
    auto m = Mat4::scale({2,3,4});
    auto t = m.point({1,-1,0}).value();
    auto n = m.normal({1,1,0}).value();
    CHECK(std::abs(dot(n,t)) < 1e-10);
    CHECK(std::abs(length(n)-1) < 1e-10);
    CHECK(!Mat4::scale({0,1,1}).normal({1,1,0}));
}
TEST(math, project_and_unproject) {
    auto projection = Mat4::perspective(1.1,16.0/9,0.1,2000);
    CHECK(!projection.point({0,0,0}));
    CHECK(std::abs(projection.point({0,0,-0.1})->z)<1e-10);
    CHECK(std::abs(projection.point({0,0,-2000})->z-1)<1e-10);
    auto inv = projection.inverse().value();
    std::mt19937 gen(2718);
    std::uniform_real_distribution<double> d(1.0,1000.0);
    for (int i=0; i<1000; ++i) {
        const Vec3 v{d(gen)/5,-d(gen)/5,-d(gen)};
        CHECK(near(inv.point(projection.point(v).value()).value(),v,1e-7));
    }
}
TEST(math, world_crossing_and_rebase) {
    const WorldPosition p{{(1LL<<55),0,-2},{1023.875,0,0}};
    const Vec3 delta{0.25,-0.5,3072};
    auto moved = p.moved(delta);
    CHECK(moved.cell[0] == p.cell[0]+1 && moved.cell[1] == -1 && moved.cell[2] == 1);
    CHECK(moved.local == Vec3{0.125,1023.5,0});
    CHECK(moved.relative_to(p)==delta);
    CHECK(p.relative_to(moved)==delta*-1);
    auto origin = p.moved({-200,15,3});
    CHECK(moved.relative_to(origin)-p.relative_to(origin)==delta);
    auto back = moved.moved(delta*-1);
    CHECK(back.cell==p.cell && back.local==p.local);
}
TEST(math, coordinate_overflow) {
    WorldPosition p{{INT64_MAX,INT64_MIN,0},{}};
    test::throws<std::overflow_error>([&]{ (void)p.moved({1024,0,0}); });
    test::throws<std::overflow_error>([&]{ (void)p.moved({0,-1,0}); });
    test::throws<std::overflow_error>([&]{ (void)p.moved({0,0,std::nan("")}); });
}
TEST(math, simd_and_bounds) {
    std::array<Vec3,257> data{};
    for (int i=0; i<257; ++i) data[i]={i*1.0,i*-0.5,0};
    const auto reference=data;
    auto bounds = Bounds::from_points(data).value();
    CHECK(bounds.min==Vec3{0,-128,0} && bounds.max==Vec3{256,0,0});
    CHECK(bounds.overlaps({{256,0,0},{258,1,1}}));
    CHECK(!bounds.overlaps({{257,0,0},{258,1,1}}));
    CHECK(!Bounds::from_points({}));
    auto a=Mat4::translation({2,3,4})*Mat4::rotation(Quaternion::axis_angle({1,4,2},0.75));
    auto b=Mat4::scale({2,-3,0.75});
    transform_affine(a*b,data);
    for (std::size_t i=0;i<data.size();++i)
        CHECK(near(data[i],a.point(b.point(reference[i]).value()).value()));
    test::throws<std::invalid_argument>([&]{ transform_affine(Mat4::perspective(1,1,1,2),data); });
}
