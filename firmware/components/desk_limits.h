#pragma once
#include <cmath>
#include <cstdint>
namespace standing_desk {
constexpr float MIN_HEIGHT_CM=62.0f, MAX_HEIGHT_CM=128.0f;
constexpr uint32_t TRAVEL_MS=40000, TRAVEL_TOTAL_MS=45000;
inline bool valid_height(float h) {return std::isfinite(h) && h>=MIN_HEIGHT_CM && h<=MAX_HEIGHT_CM;}
// Three digits: the observed display has no decimal place at/above 100 cm.
inline float normalize_height(float h) {
  if(!valid_height(h))return NAN;
  return h>=100 ? std::round(h) : std::round(h*10)/10;
}
inline float cover_height(float position) {
  return std::isfinite(position) && position>=0 && position<=1 ?
    normalize_height(MIN_HEIGHT_CM+position*(MAX_HEIGHT_CM-MIN_HEIGHT_CM)):NAN;
}
inline float cover_position(float height) {
  return valid_height(height)?(height-MIN_HEIGHT_CM)/(MAX_HEIGHT_CM-MIN_HEIGHT_CM):NAN;
}
}
