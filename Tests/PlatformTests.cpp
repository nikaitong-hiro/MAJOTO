#include "Test.hpp"
#include "Platform/Platform.hpp"
#include <array>
#include <chrono>
#include <random>
#include <thread>
namespace fs = std::filesystem;
TEST(platform, monotonic_clock) {
    ge::Stopwatch watch;
    const double initial = watch.seconds();
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
    CHECK(watch.seconds()>initial && initial>=0);
    watch.reset();
    CHECK(watch.seconds()>=0);
}
TEST(platform, contract_in_release) {
    test::throws<std::logic_error>([]{ GE_REQUIRE(false); });
    CHECK(fs::exists(ge::platform::executable_directory()/"EngineTests.exe"));
}
TEST(platform, unicode_binary_files) {
    const auto path = fs::current_path()/(L"坐标 测试-" + std::to_wstring(std::random_device{}()) + L".bin");
    CHECK(!fs::exists(path));
    const std::array input{std::byte{0},std::byte{1},std::byte{255}};
    ge::platform::write_file(path,input);
    auto bytes = ge::platform::read_file(path,input.size());
    CHECK(bytes.size()==input.size() && std::equal(bytes.begin(),bytes.end(),input.begin()));
    test::throws<std::length_error>([&]{ (void)ge::platform::read_file(path,1); });
    ge::platform::write_file(path,{});
    CHECK(ge::platform::read_file(path).empty());
    CHECK(fs::remove(path));
    test::throws<std::runtime_error>([&]{ (void)ge::platform::read_file(path); });
}
