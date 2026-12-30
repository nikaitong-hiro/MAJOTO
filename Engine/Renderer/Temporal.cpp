#include "Temporal.hpp"
#include <algorithm>
#include <cstdlib>
#include <stdexcept>

namespace ge::render {
TemporalChange temporal_change(std::span<const std::uint8_t> first,
    std::span<const std::uint8_t> middle, std::span<const std::uint8_t> last,
    unsigned jump, unsigned returnLimit) {
    if (middle.empty() || middle.size()%4 || last.size()!=middle.size() ||
        (!first.empty() && first.size()!=middle.size()) ||
        jump>765 || returnLimit>=jump)
        throw std::invalid_argument("invalid temporal image or threshold");
    TemporalChange out;
    for (std::size_t i=0;i<middle.size();i+=4) {
        auto distance=[i](auto a, auto b)->unsigned {
            return unsigned(std::abs(int(a[i])-b[i])+std::abs(int(a[i+1])-b[i+1])+
                            std::abs(int(a[i+2])-b[i+2]));
        };
        const auto delta=distance(middle,last);
        out.absoluteRgb+=delta;
        out.peak=std::max(out.peak,delta);
        if (delta<jump) continue;
        ++out.jumps;
        if (!first.empty() && distance(first,middle)>=jump &&
            distance(first,last)<=returnLimit) ++out.reversals;
    }
    return out;
}
}
