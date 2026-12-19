#include "OrbDisplayLayout.h"

using namespace orbDisplayLayout;

static_assert(fitsScreen(temperature), "temperature stays within display");
static_assert(fitsScreen(average), "average stays within display");
static_assert(fitsScreen(humidity), "humidity stays within display");
static_assert(fitsScreen(minimumMaximum), "minimum and maximum stay within display");
static_assert(fitsScreen(humidityCaption), "humidity caption stays within display");
static_assert(fitsScreen(lowerRows), "lower status rows stay within display");
static_assert(!intersects(average, humidity), "average does not overlap humidity value");
static_assert(!intersects(minimumMaximum, humidity), "extremes do not overlap humidity value");
static_assert(!intersects(average, minimumMaximum), "statistic blocks do not overlap");
static_assert(!intersects(average, temperature), "average clears temperature value");
static_assert(!intersects(minimumMaximum, temperature), "extremes clear temperature value");
static_assert(!intersects(average, humidityCaption), "average clears humidity caption");
static_assert(!intersects(minimumMaximum, humidityCaption), "extremes clear humidity caption");
static_assert(!intersects(average, lowerRows), "average clears lower status rows");
static_assert(!intersects(minimumMaximum, lowerRows), "extremes clear lower status rows");

constexpr int statisticLineHeight = 16;
static_assert(average.height >= 2 * statisticLineHeight, "average fits two font 14 lines");
static_assert(minimumMaximum.height >= 3 * statisticLineHeight, "extremes fit three font 14 lines");
static_assert(average.width >= 59, "average fits negative and three-digit values");
static_assert(minimumMaximum.width >= 61, "extremes fit the Min/Max header");
static_assert(humidity.width >= 83, "humidity fits 100.0 percent at font 22");
static_assert(humidityCaption.width >= 72, "humidity caption fits font 14");

constexpr bool insideScale(int x, int y) {
    return (x - 120) * (x - 120) + (y - 120) * (y - 120) <= 105 * 105;
}

constexpr bool clearsScale(Bounds bounds) {
    return insideScale(bounds.x, bounds.y) &&
           insideScale(bounds.x + bounds.width - 1, bounds.y) &&
           insideScale(bounds.x, bounds.y + bounds.height - 1) &&
           insideScale(bounds.x + bounds.width - 1, bounds.y + bounds.height - 1);
}

static_assert(clearsScale(average), "average clears radial scale");
static_assert(clearsScale(minimumMaximum), "extremes clear radial scale");

int main() {}
