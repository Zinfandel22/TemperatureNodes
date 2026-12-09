#pragma once

constexpr float UNAVAILABLE_SENSOR_VALUE = 0.0f;

inline float publishedSensorValue(float value) {
    return value <= -999.0f ? UNAVAILABLE_SENSOR_VALUE : value;
}
