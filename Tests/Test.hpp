#pragma once
#include "Core/Diagnostics.hpp"
#include <string_view>
#include <vector>

namespace test {
struct Case {
    std::string_view suite, name;
    void (*run)();
};
std::vector<Case>& registry();
struct Register {
    Register(Case item) { registry().push_back(item); }
};
template<class Ex, class F>
void throws(F&& f, std::source_location where = std::source_location::current()) {
    try { f(); }
    catch (const Ex&) { return; }
    ge::invariant_failed("Missing expected exception",where);
}
}
#define TEST(suite,id) static void id(); static const test::Register reg_##id({#suite,#id,id}); static void id()
#define CHECK(...) GE_REQUIRE((__VA_ARGS__))
