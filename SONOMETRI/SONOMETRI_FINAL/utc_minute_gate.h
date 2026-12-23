#pragma once
#include <cstddef>
#include <cstdint>
namespace sonometri_poc {
constexpr int64_t kUtcMinuteUs = 60000000LL;
constexpr int64_t kValidUtcUs = 1700000000000000LL;
constexpr int64_t kBoundaryMaxErrorUs = 60000LL; // PoC drift/queue guard; not timing calibration.
inline int64_t nextMinute(int64_t us) { return (us / kUtcMinuteUs + 1) * kUtcMinuteUs; }
inline size_t framesBefore(int64_t target, int64_t first, size_t count, unsigned hz) {
    if (target <= first) return 0;
    const int64_t delta = target - first;
    if (delta >= 1000000LL) return count;
    const auto n = static_cast<size_t>((delta * hz + 999999) / 1000000);
    return n < count ? n : count;
}
inline bool nearBoundary(int64_t error) {
    return error >= -kBoundaryMaxErrorUs && error <= kBoundaryMaxErrorUs;
}
}
