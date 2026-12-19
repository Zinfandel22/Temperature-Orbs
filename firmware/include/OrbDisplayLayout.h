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
constexpr Bounds average = {3, 108, 58, 26};
constexpr Bounds humidity = {64, 105, 112, 34};
constexpr Bounds minimumMaximum = {179, 108, 58, 26};
constexpr Bounds humidityCaption = {31, 137, 178, 17};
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
