#include "HubData.h"
#include <assert.h>

static_assert(effectiveNodeStatus(HubConnection::Offline, NodeStatus::Online) == NodeStatus::Offline,
              "offline Hub overrides online node");
static_assert(effectiveNodeStatus(HubConnection::Offline, NodeStatus::Unknown) == NodeStatus::Offline,
              "offline Hub overrides missing node status");
static_assert(effectiveNodeStatus(HubConnection::Offline, NodeStatus::Stale) == NodeStatus::Offline,
              "offline Hub overrides stale node");
static_assert(effectiveNodeStatus(HubConnection::Online, NodeStatus::Stale) == NodeStatus::Stale,
              "online Hub preserves stale node");
static_assert(effectiveNodeStatus(HubConnection::Online, NodeStatus::Online) == NodeStatus::Online,
              "online Hub restores node status");
static_assert(effectiveNodeStatus(HubConnection::Online, NodeStatus::Offline) == NodeStatus::Offline,
              "online Hub preserves offline node");
static_assert(effectiveNodeStatus(HubConnection::Unknown, NodeStatus::Online) == NodeStatus::Online,
              "unknown Hub preserves node status");
static_assert(effectiveNodeStatus(HubConnection::Unknown, NodeStatus::Unknown) == NodeStatus::Unknown,
              "failed polls remain unknown when Hub state is unknown");

static size_t indexForPin(uint8_t pin) {
    for (size_t i = 0; i < hubDataPinCount; ++i) {
        if (hubDataPins[i] == pin) return i;
    }
    assert(false);
    return hubDataPinCount;
}

int main() {
    JsonDocument document;
    assert(!deserializeJson(document, "true"));
    assert(decodeHubConnection(document.as<JsonVariantConst>()) == HubConnection::Online);
    assert(!deserializeJson(document, "false"));
    assert(decodeHubConnection(document.as<JsonVariantConst>()) == HubConnection::Offline);
    assert(!deserializeJson(document, R"("true")"));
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
    assert(!deserializeJson(document, R"({"v0":"72","v1":null,"v10":42,"v30":9.5,"v31":101})"));
    assert(!decodeHubReadings(document.as<JsonObjectConst>(), readings));
    assert(readings.present == 0);

    document.clear();
    assert(!deserializeJson(document, R"({"v10":"0123456789012345678901234567890123456789012345678901234567890123"})"));
    assert(!decodeHubReadings(document.as<JsonObjectConst>(), readings));
}
