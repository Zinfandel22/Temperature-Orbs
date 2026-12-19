#include "HubData.h"
#include <assert.h>
#include <stdlib.h>
#include <type_traits>

constexpr bool hubConnectionTransitions() {
    HubConnectionTracker tracker;
    if (tracker.status() != HubConnection::Unknown) return false;
    if (tracker.update(HubConnection::Online) != HubConnection::Online) return false;
    if (tracker.update(HubConnection::Unknown) != HubConnection::Online) return false;
    if (tracker.status() != HubConnection::Online) return false;
    if (tracker.update(HubConnection::Unknown) != HubConnection::Online) return false;
    for (int i = 0; i < 20; ++i) {
        if (tracker.status() != HubConnection::Online) return false;
    }
    if (tracker.update(HubConnection::Unknown) != HubConnection::Stale) return false;
    for (int i = 3; i < 11; ++i) {
        if (tracker.update(HubConnection::Unknown) != HubConnection::Stale) return false;
    }
    if (tracker.update(HubConnection::Unknown) != HubConnection::Unknown) return false;
    if (tracker.update(HubConnection::Unknown) != HubConnection::Unknown) return false;
    if (tracker.update(HubConnection::Offline) != HubConnection::Offline) return false;
    if (tracker.update(HubConnection::Unknown) != HubConnection::Offline) return false;
    if (tracker.update(HubConnection::Unknown) != HubConnection::Offline) return false;
    if (tracker.update(HubConnection::Unknown) != HubConnection::Stale) return false;
    if (tracker.update(HubConnection::Online) != HubConnection::Online) return false;
    if (tracker.update(HubConnection::Unknown) != HubConnection::Online) return false;
    tracker.reset();
    return tracker.status() == HubConnection::Unknown &&
           tracker.update(HubConnection::Unknown) == HubConnection::Unknown;
}

static_assert(hubConnectionTransitions(), "Hub status failure thresholds and recovery");
static_assert(effectiveNodeStatus(HubConnection::Stale, NodeStatus::Online) == NodeStatus::Stale,
              "disconnected Hub makes known online node stale");
static_assert(effectiveNodeStatus(HubConnection::Offline, NodeStatus::Offline) == NodeStatus::Stale,
              "offline Hub makes known offline node stale");
static_assert(effectiveNodeStatus(HubConnection::Stale, NodeStatus::Unknown) == NodeStatus::Unknown,
              "disconnected Hub preserves unknown node");
static_assert(effectiveNodeStatus(HubConnection::Offline, NodeStatus::Unknown) == NodeStatus::Unknown,
              "offline Hub preserves unknown node");
static_assert(effectiveNodeStatus(HubConnection::Online, NodeStatus::Online) == NodeStatus::Online,
              "online Hub preserves node status");
static_assert(effectiveNodeStatus(HubConnection::Unknown, NodeStatus::Offline) == NodeStatus::Offline,
              "unknown Hub preserves node status");
static_assert(sizeof(HubValues) == (hubDataPinCount - 5) * hubNumericValueSize +
                                      5 * hubDataValueSize,
              "compact storage reserves a full contact string and 25-byte numeric values");
static_assert(std::is_trivially_copyable<HubReadings>::value, "poll results can be copied by FreeRTOS");

static size_t indexForPin(uint8_t pin) {
    for (size_t i = 0; i < hubDataPinCount; ++i) {
        if (hubDataPins[i] == pin) return i;
    }
    assert(false);
    return hubDataPinCount;
}

int main() {
    HubValues slots;
    for (size_t i = 0; i < hubDataPinCount; ++i)
        snprintf(slots[i], HubValues::capacity(i), "%u", static_cast<unsigned>(i));
    for (size_t i = 0; i < hubDataPinCount; ++i)
        assert(strtoul(slots[i], nullptr, 10) == i);

    JsonDocument document;
    assert(!deserializeJson(document, "true"));
    assert(decodeHubConnection(document.as<JsonVariantConst>()) == HubConnection::Online);
    assert(!deserializeJson(document, "false"));
    assert(decodeHubConnection(document.as<JsonVariantConst>()) == HubConnection::Offline);
    assert(!deserializeJson(document, R"("false")"));
    assert(decodeHubConnection(document.as<JsonVariantConst>()) == HubConnection::Unknown);
    assert(!deserializeJson(document, "null"));
    assert(decodeHubConnection(document.as<JsonVariantConst>()) == HubConnection::Unknown);
    assert(!deserializeJson(document, R"({"error":"invalid token"})"));
    assert(decodeHubConnection(document.as<JsonVariantConst>()) == HubConnection::Unknown);
    document.clear();
    assert(!deserializeJson(document, R"({"v0":0,"v8":32.5,"v10":"OFFLINE 01:30","v14":"10:05 PM","v20":3.75,"v30":9})"));
    HubReadings readings = {};
    assert(decodeHubReadings(document.as<JsonObjectConst>(), readings));
    assert(strcmp(readings.values[indexForPin(0)], "0") == 0);
    assert(strcmp(readings.values[indexForPin(8)], "32.5") == 0);
    assert(strcmp(readings.values[indexForPin(10)], "OFFLINE 01:30") == 0);
    assert(strcmp(readings.values[indexForPin(14)], "10:05 PM") == 0);
    assert(strcmp(readings.values[indexForPin(20)], "3.75") == 0);
    assert(strcmp(readings.values[indexForPin(30)], "9") == 0);
    assert((readings.present & (uint32_t{1} << 1)) == 0);

    HubMirror mirror;
    mirror.update(readings);
    assert(mirror.pending() == readings.present);
    const size_t v0 = indexForPin(0);
    mirror.sent(v0);
    mirror.update(readings);
    assert(!(mirror.pending() & (uint32_t{1} << v0)));

    document.clear();
    assert(!deserializeJson(document, R"({"v0":71.5,"v30":-999})"));
    assert(decodeHubReadings(document.as<JsonObjectConst>(), readings));
    mirror.update(readings);
    assert(mirror.pending() & (uint32_t{1} << v0));
    assert(strcmp(mirror.value(v0), "71.5") == 0);
    assert(strcmp(mirror.value(indexForPin(30)), "-999") == 0);
    document.clear();
    assert(!deserializeJson(document, R"({"v0":0})"));
    assert(decodeHubReadings(document.as<JsonObjectConst>(), readings));
    mirror.update(readings);
    assert(!(mirror.pending() & (uint32_t{1} << v0)));
    mirror.clear();
    assert(mirror.pending() == 0);

    document.clear();
    assert(!deserializeJson(document, R"({"v0":-1.7976931348623157e308,"v10":"ONLINE 11:59 PM","v33":100})"));
    assert(decodeHubReadings(document.as<JsonObjectConst>(), readings));
    assert(strlen(readings.values[indexForPin(0)]) == hubNumericValueSize - 1);
    assert(strcmp(readings.values[indexForPin(10)], "ONLINE 11:59 PM") == 0);
    assert(strcmp(readings.values[indexForPin(33)], "100") == 0);
    mirror.update(readings);
    assert(strcmp(mirror.value(indexForPin(0)), readings.values[indexForPin(0)]) == 0);
    assert(strcmp(mirror.value(indexForPin(10)), "ONLINE 11:59 PM") == 0);
    assert(strcmp(mirror.value(indexForPin(33)), "100") == 0);

    document.clear();
    assert(!deserializeJson(document, R"({"v0":"72","v1":null,"v10":42,"v30":9.5,"v31":101})"));
    assert(!decodeHubReadings(document.as<JsonObjectConst>(), readings));
    assert(readings.present == 0);

    document.clear();
    assert(!deserializeJson(document, R"({"v10":"0123456789012345678901234567890123456789012345678901234567890123"})"));
    assert(!decodeHubReadings(document.as<JsonObjectConst>(), readings));
}
