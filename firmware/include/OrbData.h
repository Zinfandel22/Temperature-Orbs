#pragma once

#include <stdint.h>
#include <string.h>
#include <time.h>

enum class OrbField {
    None,
    Temperature,
    Humidity,
    LastContact,
    BatteryLevel
};

struct OrbPin {
    uint8_t orb;
    OrbField field;
};

enum class NodeStatus {
    Unknown,
    Online,
    Offline,
    Stale
};

constexpr bool isValidHubToken(const char* token) {
    if (!token) return false;
    unsigned length = 0;
    while (token[length]) {
        const char c = token[length];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '-' || c == '_') ||
            length >= 32) return false;
        ++length;
    }
    return length == 32;
}

constexpr bool isContactTime(const char* text) {
    return text[0] >= '0' && text[0] <= '9' &&
           text[1] >= '0' && text[1] <= '9' &&
           text[2] == ':' &&
           text[3] >= '0' && text[3] <= '5' &&
           text[4] >= '0' && text[4] <= '9' &&
           text[5] == '\0';
}

constexpr bool isContactClockTime(const char* text) {
    if (text[0] < '0' || text[0] > '9') return false;
    unsigned hour = text[0] - '0';
    unsigned i = 1;
    if (text[i] >= '0' && text[i] <= '9') {
        hour = hour * 10 + text[i] - '0';
        ++i;
    }
    return hour >= 1 && hour <= 12 &&
           text[i] == ':' &&
           text[i + 1] >= '0' && text[i + 1] <= '5' &&
           text[i + 2] >= '0' && text[i + 2] <= '9' &&
           text[i + 3] == ' ' &&
           (text[i + 4] == 'A' || text[i + 4] == 'P') &&
           text[i + 5] == 'M' && text[i + 6] == '\0';
}

constexpr NodeStatus nodeStatusFromContact(const char* text) {
    if (isContactTime(text) || isContactClockTime(text)) return NodeStatus::Online;
    if (text[0] == 'S') {
        const char stale[] = "STALE";
        unsigned i = 0;
        for (; stale[i]; ++i) {
            if (text[i] != stale[i]) return NodeStatus::Unknown;
        }
        if (text[i] == '\0') return NodeStatus::Stale;
        if (text[i] != ' ') return NodeStatus::Unknown;
        const char* time = text + i + 1;
        const bool noTime = time[0] == '-' && time[1] == '-' && time[2] == ':' &&
                            time[3] == '-' && time[4] == '-' && time[5] == '\0';
        return noTime || isContactTime(time) || isContactClockTime(time) ?
               NodeStatus::Stale : NodeStatus::Unknown;
    }
    const char online[] = "ONLINE ";
    const char offline[] = "OFFLINE ";
    const bool isOnline = text[0] == 'O' && text[1] == 'N';
    const char* prefix = isOnline ? online : offline;
    unsigned i = 0;
    for (; prefix[i]; ++i) {
        if (text[i] != prefix[i]) return NodeStatus::Unknown;
    }
    if (!isContactTime(text + i) && !isContactClockTime(text + i))
        return NodeStatus::Unknown;
    return isOnline ? NodeStatus::Online : NodeStatus::Offline;
}

inline time_t contactClockTimestamp(const char* text, time_t now) {
    if (!isContactClockTime(text)) return static_cast<time_t>(-1);
    unsigned hour = text[0] - '0';
    unsigned i = 1;
    if (text[i] != ':') hour = hour * 10 + text[i++] - '0';
    const unsigned minute = (text[i + 1] - '0') * 10 + text[i + 2] - '0';
    hour = hour % 12 + (text[i + 4] == 'P' ? 12 : 0);

    tm current;
    if (!localtime_r(&now, &current)) return static_cast<time_t>(-1);
    time_t latest = static_cast<time_t>(-1);
    for (int day = 0; day <= 1; ++day) {
        tm date = current;
        date.tm_mday -= day;
        date.tm_hour = 12;
        date.tm_min = 0;
        date.tm_sec = 0;
        date.tm_isdst = -1;
        if (mktime(&date) == static_cast<time_t>(-1)) continue;
        for (int dst = -1; dst <= 1; ++dst) {
            tm candidate = date;
            candidate.tm_hour = hour;
            candidate.tm_min = minute;
            candidate.tm_sec = 0;
            candidate.tm_isdst = dst;
            const time_t timestamp = mktime(&candidate);
            tm checked;
            if (timestamp == static_cast<time_t>(-1) || timestamp > now ||
                !localtime_r(&timestamp, &checked) ||
                checked.tm_year != date.tm_year || checked.tm_mon != date.tm_mon ||
                checked.tm_mday != date.tm_mday || checked.tm_hour != static_cast<int>(hour) ||
                checked.tm_min != static_cast<int>(minute)) continue;
            if (latest == static_cast<time_t>(-1) || timestamp > latest) latest = timestamp;
        }
    }
    return latest;
}

class NodeAge {
public:
    void clear() { valid_ = false; }

    void update(const char* text, time_t now) {
        const NodeStatus status = nodeStatusFromContact(text);
        if (status == NodeStatus::Unknown || status == NodeStatus::Offline ||
            now < 1577836800) {
            clear();
            return;
        }
        const char* value = text;
        if (strncmp(text, "ONLINE ", 7) == 0) value += 7;
        else if (strncmp(text, "STALE ", 6) == 0) value += 6;
        else if (status == NodeStatus::Stale) return;
        if (status == NodeStatus::Stale && strcmp(value, "--:--") == 0) return;
        if (valid_ && strcmp(contact_, value) == 0) return;
        time_t timestamp;
        if (isContactTime(value)) {
            const unsigned minutes = ((value[0] - '0') * 10 + value[1] - '0') * 60 +
                                     (value[3] - '0') * 10 + value[4] - '0';
            timestamp = now - minutes * 60;
        } else {
            timestamp = contactClockTimestamp(value, now);
        }
        if (timestamp == static_cast<time_t>(-1) || strlen(value) >= sizeof(contact_)) {
            clear();
            return;
        }
        strcpy(contact_, value);
        lastContact_ = timestamp;
        valid_ = true;
    }

    int minutes(time_t now) const {
        if (!valid_ || now < lastContact_) return -1;
        const time_t elapsedMinutes = (now - lastContact_) / 60;
        return elapsedMinutes >= 99 * 60 + 59 ? 99 * 60 + 59 :
               static_cast<int>(elapsedMinutes);
    }

private:
    char contact_[64] = {};
    time_t lastContact_ = 0;
    bool valid_ = false;
};

constexpr OrbPin orbPinForVirtualPin(uint16_t pin) {
    if (pin <= 3) return {static_cast<uint8_t>(pin + 1), OrbField::Temperature};
    if (pin <= 7) return {static_cast<uint8_t>(pin - 3), OrbField::Humidity};
    if (pin == 8) return {0, OrbField::Temperature};
    if (pin == 9) return {0, OrbField::Humidity};
    if (pin <= 13) return {static_cast<uint8_t>(pin - 9), OrbField::LastContact};
    if (pin == 14) return {0, OrbField::LastContact};
    if (pin >= 30 && pin <= 33) return {static_cast<uint8_t>(pin - 29), OrbField::BatteryLevel};
    return {0, OrbField::None};
}

constexpr bool isLowBatteryPercentage(int percentage) {
    return percentage < 10;
}

struct TemperatureScale {
    int minimum;
    int maximum;
};

constexpr TemperatureScale temperatureScales[] = {
    {30, 110}, {50, 90}, {40, 80}, {30, 70}
};
constexpr size_t temperatureScaleCount = sizeof(temperatureScales) / sizeof(temperatureScales[0]);

constexpr size_t nextTemperatureScale(size_t current) {
    return (current + 1) % temperatureScaleCount;
}

constexpr int temperatureScaleDegrees(double fahrenheit, TemperatureScale scale = temperatureScales[0]) {
    return fahrenheit <= scale.minimum ? 0 :
           fahrenheit >= scale.maximum ? 270 :
           static_cast<int>((fahrenheit - scale.minimum) * 270.0 / (scale.maximum - scale.minimum));
}
