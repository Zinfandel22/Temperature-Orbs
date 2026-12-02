#pragma once

#include <stdint.h>

constexpr uint32_t startupAnimationDurationMs = 10000;

constexpr int32_t startupLogoX(uint32_t elapsedMs, uint16_t logoWidth,
                               uint16_t displayWidth, uint8_t displayIndex,
                               uint8_t displayCount) {
    const uint32_t elapsed = elapsedMs < startupAnimationDurationMs ?
                             elapsedMs : startupAnimationDurationMs;
    const int32_t distance = static_cast<int32_t>(logoWidth) +
                             static_cast<int32_t>(displayWidth) * displayCount;
    return static_cast<int32_t>(displayWidth) * displayCount -
           static_cast<int32_t>(elapsed * distance / startupAnimationDurationMs) -
           static_cast<int32_t>(displayWidth) * displayIndex;
}
