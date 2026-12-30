#pragma once
#include <chrono>
#include <source_location>
#include <stdexcept>
#include <string_view>

namespace ge {
enum class Level { info, warning, error };
void log(Level level, std::string_view text);
[[noreturn]] void invariant_failed(std::string_view expression,
                                  std::source_location where = std::source_location::current());

class Stopwatch {
    using Clock = std::chrono::steady_clock;
    Clock::time_point start_ = Clock::now();
public:
    void reset() noexcept { start_ = Clock::now(); }
    [[nodiscard]] double seconds() const noexcept {
        return std::chrono::duration<double>(Clock::now() - start_).count();
    }
};
} // namespace ge

// Public contracts remain active in optimized builds as well.
#define GE_REQUIRE(expression) ((expression) ? (void)0 : ::ge::invariant_failed(#expression))
