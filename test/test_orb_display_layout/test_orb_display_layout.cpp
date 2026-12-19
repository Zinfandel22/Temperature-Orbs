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

int main() {}
