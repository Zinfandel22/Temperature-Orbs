#include "OrbDisplayLayout.h"

using namespace orbDisplayLayout;

static_assert(fitsScreen(temperature), "temperature stays within display");
static_assert(minimum.x + minimum.width == average.x &&
              average.x + average.width == maximum.x &&
              minimum.width == average.width && average.width == maximum.width,
              "Min, Avg, Max are evenly spaced left to right");
static_assert(minimum.y == average.y && average.y == maximum.y,
              "statistics share the same rows");
static_assert(minimum.x == 30 && average.x == 90 && maximum.x == 150 &&
              minimum.y == 98 && minimum.height == 37 &&
              average.height == 37 && maximum.height == 37,
              "statistics leave room for both font lines without changing columns");
static_assert(temperature.y + temperature.height - minimum.y == 5,
              "statistics overlap only the bottom five pixels of the temperature bounds");
static_assert(!intersects(humidity, minimum) && !intersects(humidity, average) &&
              !intersects(humidity, maximum), "statistics clear humidity");
static_assert(!intersects(humidity, connection) && !intersects(connection, contact) &&
              !intersects(contact, status), "humidity and lower rows do not overlap");
static_assert(!intersects(status, scaleMinimum) && !intersects(status, scaleMaximum),
              "status clears bottom scale labels");
static_assert(scaleMinimum.x == 67 && scaleMinimum.y == 210 &&
              scaleMaximum.x == 147 && scaleMaximum.y == 210,
              "scale labels stay at PR #8 positions because moving up overlaps status bounds");

constexpr int statisticValueLineHeight = 19;
constexpr int statisticCaptionLineHeight = 17;
static_assert(minimum.height >= statisticValueLineHeight + statisticCaptionLineHeight + 1 &&
              average.height >= statisticValueLineHeight + statisticCaptionLineHeight + 1 &&
              maximum.height >= statisticValueLineHeight + statisticCaptionLineHeight + 1,
              "statistics fit the Montserrat 16 value and Montserrat 14 caption");
static_assert(minimum.width >= 59, "statistics fit negative and three-digit values");
static_assert(humidity.width >= 83, "humidity fits 100.0 percent at font 22");

constexpr bool insideScale(int x, int y) {
    return (x - 120) * (x - 120) + (y - 120) * (y - 120) <= 105 * 105;
}

constexpr bool clearsScale(Bounds bounds) {
    return insideScale(bounds.x, bounds.y) &&
           insideScale(bounds.x + bounds.width - 1, bounds.y) &&
           insideScale(bounds.x, bounds.y + bounds.height - 1) &&
           insideScale(bounds.x + bounds.width - 1, bounds.y + bounds.height - 1);
}

static_assert(clearsScale(minimum) && clearsScale(average) && clearsScale(maximum),
              "statistics clear radial scale");
static_assert(clearsScale(humidity) && clearsScale(connection) && clearsScale(contact),
              "humidity and upper rows clear radial scale");

constexpr bool insideDisplay(int x, int y) {
    return (x - 120) * (x - 120) + (y - 120) * (y - 120) <= 118 * 118;
}

constexpr bool insideDisplay(Bounds bounds) {
    return fitsScreen(bounds) &&
           insideDisplay(bounds.x, bounds.y) &&
           insideDisplay(bounds.x + bounds.width - 1, bounds.y) &&
           insideDisplay(bounds.x, bounds.y + bounds.height - 1) &&
           insideDisplay(bounds.x + bounds.width - 1, bounds.y + bounds.height - 1);
}

static_assert(insideDisplay(status) && insideDisplay(scaleMinimum) && insideDisplay(scaleMaximum),
              "lower text stays within the circular display");
static_assert(status.y - 120 >= 120 - status.x &&
              status.y - 120 >= status.x + status.width - 1 - 120,
              "status clears the lower gap between radial scale ends");

int main() {}
