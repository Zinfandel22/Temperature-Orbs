#include "OrbData.h"
#include "StartupAnimation.h"
#include <assert.h>
#include <stdlib.h>

constexpr bool hasMapping(uint16_t pin, uint8_t orb, OrbField field) {
    return orbPinForVirtualPin(pin).orb == orb &&
           orbPinForVirtualPin(pin).field == field;
}

constexpr bool allNodeMappings() {
    for (uint16_t node = 0; node < 4; ++node) {
        const uint8_t orb = static_cast<uint8_t>(node + 1);
        if (!hasMapping(node, orb, OrbField::Temperature) ||
            !hasMapping(node + 4, orb, OrbField::Humidity) ||
            !hasMapping(node + 10, orb, OrbField::LastContact) ||
            !hasMapping(node + 30, orb, OrbField::BatteryLevel)) return false;
    }
    return true;
}

static_assert(allNodeMappings(), "all node datastreams");
static_assert(startupLogoX(0, 482, 240, 4, 5) == 240, "logo begins off the right edge");
static_assert(startupLogoX(5000, 482, 240, 0, 5) == 359, "logo halfway across the display strip");
static_assert(startupLogoX(5000, 482, 240, 1, 5) == 119, "adjacent displays share one coordinate system");
static_assert(startupLogoX(10000, 482, 240, 0, 5) == -482, "logo exits the first display at ten seconds");
static_assert(startupLogoX(11000, 482, 240, 0, 5) == -482, "logo position is capped after ten seconds");
static_assert(hasMapping(8, 0, OrbField::Temperature), "hub temperature");
static_assert(hasMapping(9, 0, OrbField::Humidity), "hub humidity");
static_assert(hasMapping(14, 0, OrbField::LastContact), "hub contact");
static_assert(hasMapping(0, 1, OrbField::Temperature), "node 1 temperature");
static_assert(hasMapping(3, 4, OrbField::Temperature), "node 4 temperature");
static_assert(hasMapping(4, 1, OrbField::Humidity), "node 1 humidity");
static_assert(hasMapping(7, 4, OrbField::Humidity), "node 4 humidity");
static_assert(hasMapping(10, 1, OrbField::LastContact), "node 1 contact");
static_assert(hasMapping(13, 4, OrbField::LastContact), "node 4 contact");
static_assert(hasMapping(20, 0, OrbField::None), "node 1 voltage is not displayed");
static_assert(hasMapping(23, 0, OrbField::None), "node 4 voltage is not displayed");
static_assert(hasMapping(30, 1, OrbField::BatteryLevel), "node 1 battery");
static_assert(hasMapping(33, 4, OrbField::BatteryLevel), "node 4 battery");
static_assert(hasMapping(15, 0, OrbField::None), "unused pin");
static_assert(hasMapping(24, 0, OrbField::None), "unused voltage pin");
static_assert(hasMapping(34, 0, OrbField::None), "unused battery pin");
static_assert(isLowBatteryPercentage(0), "empty battery");
static_assert(isLowBatteryPercentage(9), "below low battery threshold");
static_assert(!isLowBatteryPercentage(10), "at low battery threshold");
static_assert(!isLowBatteryPercentage(100), "full battery");
static_assert(temperatureScaleDegrees(20) == 0, "clamp below 30 F");
static_assert(temperatureScaleDegrees(30) == 0, "scale minimum");
static_assert(temperatureScaleDegrees(70) == 135, "scale midpoint");
static_assert(temperatureScaleDegrees(110) == 270, "scale maximum");
static_assert(temperatureScaleDegrees(120) == 270, "clamp above 110 F");
static_assert(temperatureScaleDegrees(49, temperatureScales[1]) == 0, "50-90 lower clamp");
static_assert(temperatureScaleDegrees(70, temperatureScales[1]) == 135, "50-90 midpoint");
static_assert(temperatureScaleDegrees(91, temperatureScales[1]) == 270, "50-90 upper clamp");
static_assert(temperatureScaleDegrees(60, temperatureScales[2]) == 135, "40-80 midpoint");
static_assert(temperatureScaleDegrees(80, temperatureScales[2]) == 270, "40-80 maximum");
static_assert(temperatureScaleDegrees(50, temperatureScales[3]) == 135, "30-70 midpoint");
static_assert(temperatureScaleDegrees(70, temperatureScales[3]) == 270, "30-70 maximum");
static_assert(nextTemperatureScale(0) == 1 && nextTemperatureScale(1) == 2 &&
              nextTemperatureScale(2) == 3 && nextTemperatureScale(3) == 0, "cycle all scales");
static_assert(isValidHubToken("0123456789abcdefghijABCDEFGHIJ-_"), "valid Hub token");
static_assert(!isValidHubToken(nullptr), "null Hub token");
static_assert(!isValidHubToken(""), "empty Hub token");
static_assert(!isValidHubToken("0123456789abcdefghijABCDEFGHIJ-"), "short Hub token");
static_assert(!isValidHubToken("0123456789abcdefghijABCDEFGHIJ-__"), "long Hub token");
static_assert(!isValidHubToken("0123456789abcdefghijABCDEFGHIJ &"), "invalid Hub token characters");
static_assert(nodeStatusFromContact("00:00") == NodeStatus::Online, "online after a report");
static_assert(nodeStatusFromContact("01:29") == NodeStatus::Online, "online before timeout");
static_assert(nodeStatusFromContact("OFFLINE 01:30") == NodeStatus::Offline, "offline at timeout");
static_assert(nodeStatusFromContact("OFFLINE 99:59") == NodeStatus::Offline, "capped elapsed time");
static_assert(nodeStatusFromContact("ONLINE 10:06 PM") == NodeStatus::Online, "online clock time");
static_assert(nodeStatusFromContact("ONLINE 1:05 AM") == NodeStatus::Online, "single-digit hour");
static_assert(nodeStatusFromContact("10:06 PM") == NodeStatus::Online, "unprefixed Hub time");
static_assert(nodeStatusFromContact("OFFLINE 12:00 AM") == NodeStatus::Offline, "offline clock time");
static_assert(nodeStatusFromContact("STALE") == NodeStatus::Stale, "stale without a time");
static_assert(nodeStatusFromContact("STALE 01:07 PM") == NodeStatus::Stale, "stale clock time");
static_assert(nodeStatusFromContact("STALE 01:30") == NodeStatus::Stale, "stale elapsed time");
static_assert(nodeStatusFromContact("STALE --:--") == NodeStatus::Stale, "stale unsynchronized time");
static_assert(nodeStatusFromContact("STALE bad") == NodeStatus::Unknown, "invalid stale time");
static_assert(nodeStatusFromContact("STALE 01:07 PM extra") == NodeStatus::Unknown, "extra stale suffix");
static_assert(nodeStatusFromContact("STALE ") == NodeStatus::Unknown, "empty stale time");
static_assert(nodeStatusFromContact("STALEST") == NodeStatus::Unknown, "invalid stale prefix");
static_assert(nodeStatusFromContact("ONLINE 00:06 PM") == NodeStatus::Unknown, "invalid clock hour");
static_assert(nodeStatusFromContact("ONLINE 13:06 PM") == NodeStatus::Unknown, "invalid clock hour");
static_assert(nodeStatusFromContact("ONLINE 10:60 PM") == NodeStatus::Unknown, "invalid clock minutes");
static_assert(nodeStatusFromContact("ONLINE 10:06 XM") == NodeStatus::Unknown, "invalid clock suffix");
static_assert(nodeStatusFromContact("ONLINE 10:06 P") == NodeStatus::Unknown, "truncated clock suffix");
static_assert(nodeStatusFromContact("ONLINE 10:06 PM extra") == NodeStatus::Unknown, "extra clock suffix");
static_assert(nodeStatusFromContact("--:--") == NodeStatus::Unknown, "no contact yet");
static_assert(nodeStatusFromContact("") == NodeStatus::Unknown, "empty contact");
static_assert(nodeStatusFromContact("OFFLINE") == NodeStatus::Unknown, "missing offline time");
static_assert(nodeStatusFromContact("OFFLINE 100:00") == NodeStatus::Unknown, "hours exceed cap");
static_assert(nodeStatusFromContact("12:60") == NodeStatus::Unknown, "invalid minutes");
static_assert(nodeStatusFromContact("12:34 extra") == NodeStatus::Unknown, "unexpected suffix");
static_assert(nodeStatusFromContact("offline 12:34") == NodeStatus::Unknown, "unexpected format");

static time_t localTimestamp(int year, int month, int day, int hour, int minute, int dst = -1) {
    tm value = {};
    value.tm_year = year - 1900;
    value.tm_mon = month - 1;
    value.tm_mday = day;
    value.tm_hour = hour;
    value.tm_min = minute;
    value.tm_isdst = dst;
    return mktime(&value);
}

int main() {
    assert(setenv("TZ", "UTC0", 1) == 0);
    tzset();
    const time_t now = localTimestamp(2026, 1, 2, 0, 20);
    NodeAge age;
    age.update("11:50 PM", now);
    assert(age.minutes(now) == 30);
    age.update("11:50 PM", now + 59 * 60);
    assert(age.minutes(now + 59 * 60) == 89);
    assert(age.minutes(now + 60 * 60) == 90);
    age.update("STALE 11:50 PM", now + 24 * 60 * 60);
    assert(age.minutes(now + 24 * 60 * 60) == 24 * 60 + 30);
    age.update("STALE", now + 24 * 60 * 60);
    age.update("STALE --:--", now + 24 * 60 * 60);
    assert(age.minutes(now + 24 * 60 * 60) == 24 * 60 + 30);
    assert(age.minutes(now + (99 * 60 + 28) * 60) == 99 * 60 + 58);
    assert(age.minutes(now + (99 * 60 + 29) * 60) == 99 * 60 + 59);
    assert(age.minutes(now + (100 * 60) * 60) == 99 * 60 + 59);
    age.update("12:19 AM", now);
    assert(age.minutes(now) == 1);
    age.update("STALE 12:19 AM", now);
    assert(age.minutes(now) == 1);
    age.update("OFFLINE 12:19 AM", now);
    assert(age.minutes(now) == -1);
    age.update("STALE --:--", now);
    assert(age.minutes(now) == -1);
    age.update("STALE 01:30", now);
    assert(age.minutes(now + 60) == 91);
    age.update("STALE 01:30", now + 60);
    assert(age.minutes(now + 120) == 92);
    age.update("--:--", now);
    assert(age.minutes(now) == -1);
    age.update("ONLINE 00:05", now);
    assert(age.minutes(now + 60) == 6);
    age.update("ONLINE 00:05", 0);
    assert(age.minutes(now) == -1);

    assert(setenv("TZ", "PST8PDT,M3.2.0,M11.1.0", 1) == 0);
    tzset();
    const time_t spring = localTimestamp(2026, 3, 8, 3, 10, 1);
    age.update("1:55 AM", spring);
    assert(age.minutes(spring) == 15);
    const time_t fall = localTimestamp(2026, 11, 1, 1, 10, 0);
    age.update("1:50 AM", fall);
    assert(age.minutes(fall) == 20);
}
