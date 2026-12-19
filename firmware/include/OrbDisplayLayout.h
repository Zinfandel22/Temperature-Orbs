#pragma once

namespace orbDisplayLayout {

struct Bounds {
    int x;
    int y;
    int width;
    int height;
};

constexpr int screenWidth = 240;
constexpr int screenHeight = 240;
constexpr Bounds temperature = {31, 55, 178, 48};
constexpr Bounds average = {18, 111, 59, 32};
constexpr Bounds humidity = {77, 105, 83, 24};
constexpr Bounds minimumMaximum = {160, 103, 61, 48};
constexpr Bounds humidityCaption = {77, 137, 83, 17};
constexpr Bounds lowerRows = {31, 154, 178, 56};

constexpr bool intersects(Bounds left, Bounds right) {
    return left.x < right.x + right.width && right.x < left.x + left.width &&
           left.y < right.y + right.height && right.y < left.y + left.height;
}

constexpr bool fitsScreen(Bounds bounds) {
    return bounds.x >= 0 && bounds.y >= 0 &&
           bounds.x + bounds.width <= screenWidth &&
           bounds.y + bounds.height <= screenHeight;
}

}
