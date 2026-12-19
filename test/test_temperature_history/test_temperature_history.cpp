#include "TemperatureHistory.h"
#include <assert.h>
#include <float.h>
#include <math.h>

int main() {
    constexpr uint32_t interval = TemperatureHistory::sampleIntervalMs;
    constexpr uint32_t window = TemperatureHistory::windowMs;
    TemperatureHistory history;
    assert(history.statistics().count == 0);
    assert(!history.update(0, false, 70));
    assert(!history.update(0, true, -999));
    assert(!history.update(0, true, NAN));
    assert(!history.update(0, true, INFINITY));
    assert(!history.update(0, true, DBL_MAX));
    assert(history.update(0, true, 70));
    auto stats = history.statistics();
    assert(stats.count == 1 && stats.average == 70 && stats.minimum == 70 && stats.maximum == 70);
    assert(!history.update(interval - 1, true, 80));
    assert(!history.update(interval, false, 80));
    assert(history.update(interval + 1, true, 80));
    stats = history.statistics();
    assert(stats.count == 2 && stats.average == 75 && stats.minimum == 70 && stats.maximum == 80);
    assert(!history.update(window, false, 0));
    assert(history.update(window + 1, false, 0));
    stats = history.statistics();
    assert(stats.count == 1 && stats.average == 80 && stats.minimum == 80 && stats.maximum == 80);
    assert(history.update(window + interval + 2, false, 0));
    assert(history.statistics().count == 0);
    assert(history.update(window + interval + 3, true, 42));

    TemperatureHistory full;
    for (size_t i = 0; i < TemperatureHistory::capacity; ++i)
        assert(full.update(static_cast<uint32_t>(i) * interval, true, i));
    stats = full.statistics();
    assert(stats.count == 144 && stats.average == 71.5f && stats.minimum == 0 && stats.maximum == 143);
    assert(full.update(window, true, 144));
    stats = full.statistics();
    assert(stats.count == 144 && stats.average == 72.5f && stats.minimum == 1 && stats.maximum == 144);

    TemperatureHistory isolated[5];
    assert(isolated[1].update(100, true, 10));
    assert(isolated[4].update(100, true, 90));
    assert(isolated[0].statistics().count == 0);
    assert(isolated[1].statistics().average == 10);
    assert(isolated[4].statistics().average == 90);

    TemperatureHistory wrap;
    const uint32_t start = UINT32_MAX - interval / 2;
    assert(wrap.update(start, true, 1));
    assert(wrap.update(start + interval, true, 2));
    assert(wrap.statistics().count == 2);
    assert(wrap.update(start + window + 1, false, 0));
    assert(wrap.statistics().count == 1);

    assert(eligibleTemperatureReading(true, true, false, false, NodeStatus::Unknown, -1));
    assert(!eligibleTemperatureReading(false, true, false, false, NodeStatus::Unknown, -1));
    assert(!eligibleTemperatureReading(true, false, false, false, NodeStatus::Unknown, -1));
    assert(eligibleTemperatureReading(true, true, true, true, NodeStatus::Online, 29));
    assert(!eligibleTemperatureReading(true, true, true, false, NodeStatus::Online, 1));
    assert(!eligibleTemperatureReading(true, true, true, true, NodeStatus::Stale, 1));
    assert(!eligibleTemperatureReading(true, true, true, true, NodeStatus::Offline, 1));
    assert(!eligibleTemperatureReading(true, true, true, true, NodeStatus::Unknown, 1));
    assert(!eligibleTemperatureReading(true, true, true, true, NodeStatus::Online, -1));
    assert(!eligibleTemperatureReading(true, true, true, true, NodeStatus::Online, 30));
}
