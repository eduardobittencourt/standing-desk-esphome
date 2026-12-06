#pragma once
#include <array>
#include <cstdint>
#ifdef ESP_PLATFORM
#include "driver/gpio.h"
#endif

namespace standing_desk {
constexpr uint32_t TEST_PULSE_MS = 200;
inline uint8_t bounded_test_key(uint32_t now, uint32_t deadline, uint8_t key) {
  return static_cast<int32_t>(now - deadline) >= 0 ? 0 : key;
}
inline std::array<uint8_t, 5> keyboard_frame(uint8_t key) {
  return {0xA5, 0x00, key, 0x01, static_cast<uint8_t>(key + 1)};
}
}  // namespace standing_desk
