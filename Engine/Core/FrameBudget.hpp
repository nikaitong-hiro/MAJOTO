#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <span>
#include <stdexcept>

namespace ge {
// Wall-clock milliseconds in presentation order. Measure consecutive overruns
// before sorting for percentiles. A 30 Hz violation is also a 60 Hz overrun.
struct FrameBudget {
    std::size_t over60{},over30{};
    double longestMs{};
    static FrameBudget measure(std::span<const double> samples){
        FrameBudget report;
        double run=0.;
        for(double ms:samples){
            if(!std::isfinite(ms)||ms<0.)throw std::invalid_argument("invalid frame time");
            if(ms>1000./60.){
                ++report.over60;
                run+=ms;
                report.longestMs=std::max(report.longestMs,run);
            }else run=0.;
            report.over30+=ms>1000./30.;
        }
        return report;
    }
};
}
