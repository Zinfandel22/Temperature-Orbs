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
constexpr Bounds minimum = {30, 103, 60, 32};
constexpr Bounds average = {90, 103, 60, 32};
constexpr Bounds maximum = {150, 103, 60, 32};
constexpr Bounds humidity = {78, 135, 84, 26};
constexpr Bounds connection = {46, 161, 148, 16};
constexpr Bounds contact = {46, 177, 148, 16};
constexpr Bounds status = {46, 194, 148, 16};
constexpr Bounds scaleMinimum = {67, 210, 26, 16};
constexpr Bounds scaleMaximum = {147, 210, 26, 16};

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
