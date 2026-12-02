#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>

constexpr time_t MIN_VALID_CLOCK_TIME = 1609459200;
constexpr uint32_t NODE_OFFLINE_ATTEMPTS = 3;
constexpr int64_t NODE_OFFLINE_US = NODE_OFFLINE_ATTEMPTS * 10LL * 60LL * 1000000LL;

inline bool nodeContactIsStale(int64_t nowUs, int64_t lastContactUs) {
    return nowUs - lastContactUs >= NODE_OFFLINE_US;
}

inline void formatNodeContactStatus(bool stale, const char *contactTime, char *buffer, size_t size) {
    snprintf(buffer, size, "%s %s", stale ? "STALE" : "ONLINE", contactTime);
}

inline void formatContactTime(const tm &localTime, char *buffer, size_t size) {
    int hour = localTime.tm_hour % 12;
    if (hour == 0) hour = 12;
    snprintf(buffer, size, "%02d:%02d %s", hour, localTime.tm_min,
             localTime.tm_hour < 12 ? "AM" : "PM");
}
