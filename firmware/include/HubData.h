#pragma once

#include <ArduinoJson.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "OrbData.h"

constexpr uint8_t hubDataPins[] = {
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14,
    20, 21, 22, 23, 30, 31, 32, 33
};
constexpr size_t hubDataPinCount = sizeof(hubDataPins) / sizeof(hubDataPins[0]);
constexpr size_t hubDataValueSize = 64;
constexpr size_t hubNumericValueSize = 25;

constexpr bool hubContactLayoutMatches() {
    for (size_t i = 0; i < hubDataPinCount; ++i) {
        if ((i >= 10 && i <= 14) !=
            (orbPinForVirtualPin(hubDataPins[i]).field == OrbField::LastContact)) return false;
    }
    return hubDataPinCount >= 15;
}
static_assert(hubContactLayoutMatches(), "Hub value storage requires contact pins at indices 10-14");

class HubValues {
public:
    static constexpr size_t capacity(size_t index) {
        return index >= 10 && index <= 14 ? hubDataValueSize : hubNumericValueSize;
    }

    char* operator[](size_t index) {
        return index >= 10 && index <= 14 ? contact_[index - 10] :
               numeric_[index < 10 ? index : index - 5];
    }
    const char* operator[](size_t index) const {
        return index >= 10 && index <= 14 ? contact_[index - 10] :
               numeric_[index < 10 ? index : index - 5];
    }

private:
    char numeric_[hubDataPinCount - 5][hubNumericValueSize] = {};
    char contact_[5][hubDataValueSize] = {};
};

enum class HubConnection {
    Unknown,
    Online,
    Stale,
    Offline
};

inline HubConnection decodeHubConnection(JsonVariantConst value) {
    if (!value.is<bool>()) return HubConnection::Unknown;
    return value.as<bool>() ? HubConnection::Online : HubConnection::Offline;
}

class HubConnectionTracker {
public:
    constexpr void reset() {
        failedChecks_ = 0;
        status_ = HubConnection::Unknown;
    }

    constexpr HubConnection status() const { return status_; }

    constexpr HubConnection update(HubConnection observation) {
        if (observation == HubConnection::Online || observation == HubConnection::Offline) {
            failedChecks_ = 0;
            status_ = observation;
        } else {
            if (failedChecks_ < 12) ++failedChecks_;
            if (failedChecks_ >= 12) status_ = HubConnection::Unknown;
            else if (failedChecks_ >= 3) status_ = HubConnection::Stale;
        }
        return status_;
    }

private:
    uint8_t failedChecks_ = 0;
    HubConnection status_ = HubConnection::Unknown;
};

constexpr NodeStatus effectiveNodeStatus(HubConnection hub, NodeStatus node) {
    return (hub == HubConnection::Stale || hub == HubConnection::Offline) &&
           node != NodeStatus::Unknown ? NodeStatus::Stale : node;
}

struct HubReadings {
    HubValues values;
    uint32_t present;
};

inline bool decodeHubReadings(JsonObjectConst object, HubReadings& readings) {
    readings.present = 0;
    for (size_t i = 0; i < hubDataPinCount; ++i) {
        char key[5];
        snprintf(key, sizeof(key), "v%u", static_cast<unsigned>(hubDataPins[i]));
        JsonVariantConst value = object[key];
        const OrbField field = orbPinForVirtualPin(hubDataPins[i]).field;
        if (field == OrbField::LastContact) {
            const char* text = value.as<const char*>();
            if (!text || strlen(text) >= hubDataValueSize) continue;
            memcpy(readings.values[i], text, strlen(text) + 1);
        } else {
            if (!value.is<double>()) continue;
            const double number = value.as<double>();
            if (!isfinite(number) ||
                (field == OrbField::BatteryLevel && number != -999 &&
                 (number < 0 || number > 100 || number != floor(number)))) continue;
            const int length = snprintf(readings.values[i], HubValues::capacity(i), "%.17g",
                                        number);
            if (length < 0 || static_cast<size_t>(length) >= HubValues::capacity(i)) continue;
        }
        readings.present |= uint32_t{1} << i;
    }
    return readings.present != 0;
}

class HubMirror {
public:
    void clear() {
        sent_ = 0;
        pending_ = 0;
    }

    void update(const HubReadings& readings) {
        for (size_t i = 0; i < hubDataPinCount; ++i) {
            const uint32_t bit = uint32_t{1} << i;
            if (!(readings.present & bit)) continue;
            memcpy(values_[i], readings.values[i], strlen(readings.values[i]) + 1);
            if (!(sent_ & bit) || strcmp(sentValues_[i], values_[i]) != 0) {
                pending_ |= bit;
            } else {
                pending_ &= ~bit;
            }
        }
    }

    uint32_t pending() const { return pending_; }
    const char* value(size_t index) const { return values_[index]; }
    void sent(size_t index) {
        memcpy(sentValues_[index], values_[index], strlen(values_[index]) + 1);
        const uint32_t bit = uint32_t{1} << index;
        sent_ |= bit;
        pending_ &= ~bit;
    }

private:
    HubValues values_;
    HubValues sentValues_;
    uint32_t sent_ = 0;
    uint32_t pending_ = 0;
};
