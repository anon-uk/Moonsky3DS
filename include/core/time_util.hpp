#pragma once

#include <cstdint>
#include <ctime>
#include <string>

namespace moonsky {

// Parse ISO-8601 UTC timestamp (e.g. "2026-11-30T16:40:00.123Z") to epoch seconds.
// Returns 0 on failure.
int64_t parseIso8601(const std::string& iso);

// Generate current UTC timestamp in RFC3339 format (e.g. "2026-11-30T16:40:00.000Z")
std::string nowIso8601();

// Format relative time vs now ("now", "42s", "5m", "3h", "4d", "Nov 30")
std::string formatRelativeTime(const std::string& iso, int64_t nowEpoch = 0);

// Format local clock string ("14:35")
std::string formatClockTime();

// Format compact social counters ("999", "1.2K", "3.4M")
std::string formatCompactCount(int64_t count);

// Monotonic milliseconds for smooth 60fps spring animation dt
uint64_t monotonicMs();

} // namespace moonsky
