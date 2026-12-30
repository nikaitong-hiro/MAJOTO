#include "Test.hpp"
#include "Platform/Platform.hpp"
#include <iostream>
namespace test {
std::vector<Case>& registry() {
    static std::vector<Case> tests;
    return tests;
}
}
int main(int argc, char** argv) {
    ge::platform::enable_console_utf8();
    std::cout<<std::unitbuf;
    int attempted = 0, failed = 0;
    for (const auto& t : test::registry()) {
        if (argc > 1 && t.suite != argv[1]) continue;
        ++attempted;
        try {
            t.run();
            std::cout << "PASS " << t.suite << "." << t.name << '\n';
        } catch (const std::exception& e) {
            ++failed;
            std::cerr << "FAIL " << t.suite << "." << t.name << " " << e.what() << '\n';
        }
    }
    std::cout << (attempted-failed) << "/" << attempted << " cases passed\n";
    return !attempted || failed ? 1 : 0;
}
