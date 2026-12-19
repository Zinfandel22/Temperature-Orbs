#pragma once

#include <float.h>
#include <math.h>
#include <stddef.h>
#include <stdint.h>

#include "OrbData.h"

constexpr bool eligibleTemperatureReading(bool hubOnline, bool temperaturePresent,
                                          bool isNode, bool contactPresent,
                                          NodeStatus status, int ageMinutes) {
    return hubOnline && temperaturePresent &&
           (!isNode || (contactPresent && status == NodeStatus::Online &&
                        ageMinutes >= 0 && ageMinutes < 30));
}

class TemperatureHistory {
public:
    static constexpr size_t capacity = 144;
    static constexpr uint32_t sampleIntervalMs = 10 * 60 * 1000UL;
    static constexpr uint32_t windowMs = 24 * 60 * 60 * 1000UL;

    struct Statistics {
        float average;
        float minimum;
        float maximum;
        size_t count;
    };

    bool update(uint32_t now, bool fresh, double temperature) {
        bool changed = false;
        while (count_ && uint32_t(now - times_[oldest_]) > windowMs) {
            oldest_ = (oldest_ + 1) % capacity;
            --count_;
            changed = true;
        }
        if (!count_) hasSampleTime_ = false;
        if (fresh && temperature != -999 && isfinite(temperature) &&
            temperature >= -FLT_MAX && temperature <= FLT_MAX &&
            (!hasSampleTime_ || uint32_t(now - lastSample_) >= sampleIntervalMs)) {
            if (count_ == capacity) {
                oldest_ = (oldest_ + 1) % capacity;
                --count_;
            }
            const size_t index = (oldest_ + count_) % capacity;
            values_[index] = static_cast<float>(temperature);
            times_[index] = now;
            ++count_;
            lastSample_ = now;
            hasSampleTime_ = true;
            changed = true;
        }
        return changed;
    }

    Statistics statistics() const {
        Statistics result = {};
        result.count = count_;
        if (!count_) return result;
        double sum = 0;
        result.minimum = result.maximum = values_[oldest_];
        for (size_t i = 0; i < count_; ++i) {
            const float value = values_[(oldest_ + i) % capacity];
            sum += value;
            if (value < result.minimum) result.minimum = value;
            if (value > result.maximum) result.maximum = value;
        }
        result.average = static_cast<float>(sum / count_);
        return result;
    }

private:
    float values_[capacity] = {};
    uint32_t times_[capacity] = {};
    size_t oldest_ = 0;
    size_t count_ = 0;
    uint32_t lastSample_ = 0;
    bool hasSampleTime_ = false;
};
