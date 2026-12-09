#pragma once

#include <chrono>

namespace bt
{
// The one monotonic clock all beat timing uses (QueryPerformanceCounter on Windows).
inline double hostNow()
{
    using namespace std::chrono;
    return duration<double> (steady_clock::now().time_since_epoch()).count();
}
} // namespace bt
