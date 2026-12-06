#pragma once
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>

namespace standing_desk {
struct Display {
  std::string text;
  float height_cm{NAN};
  bool locked{false};
  bool blank{false};
  bool store_prompt{false};
};

// Observed CT08-JS stream: 5A, three segment bytes, status, additive checksum.
class Parser {
 public:
  bool feed(uint8_t byte) {
    if (size_ == 0 && byte != 0x5A) return false;
    frame_[size_++] = byte;
    if (size_ != frame_.size()) return false;
    uint8_t sum = frame_[1] + frame_[2] + frame_[3] + frame_[4];
    if (sum == frame_[5]) {
      size_ = 0;
      return true;
    }
    // Keep a possible partial frame after noise, a missing byte or bad checksum.
    size_ = 0;
    for (size_t i = 1; i < frame_.size(); ++i) {
      if (frame_[i] == 0x5A) {
        size_ = frame_.size() - i;
        for (size_t j = 0; j < size_; ++j) frame_[j] = frame_[i + j];
        break;
      }
    }
    return false;
  }

  const std::array<uint8_t, 6> &frame_bytes() const { return frame_; }

  Display display() const {
    Display result;
    result.locked = frame_[1] == 0x40 && frame_[2] == 0x40 && frame_[3] == 0x40;
    // Only the two observed all-segments-off frames count as a blank screen.
    result.blank = frame_[1]==0 && frame_[2]==0 && frame_[3]==0 &&
                   (frame_[4]==0 || frame_[4]==0x10);
    // Captured S- and S-only blink phases, before choosing a memory slot.
    result.store_prompt = frame_[1]==0x6D && (frame_[2]==0x40 || frame_[2]==0) &&
                          frame_[3]==0 && frame_[4]==0x10;
    unsigned number = 0;
    int point_after = -1;
    bool numeric = true;
    for (int i = 0; i < 3; ++i) {
      const auto segment = frame_[i + 1];
      const int digit = digit_value(segment & 0x7F);
      const char glyph = digit >= 0 ? static_cast<char>('0' + digit) : letter_value(segment & 0x7F);
      result.text += glyph;
      if (digit < 0) numeric = false;
      else number = number * 10 + digit;
      if (segment & 0x80) {
        if (point_after >= 0) numeric = false;
        point_after = i;
        result.text += '.';
      }
    }
    if (numeric) {
      float divisor = 1;
      if (point_after >= 0)
        for (int i = point_after + 1; i < 3; ++i) divisor *= 10;
      result.height_cm = number / divisor;
    }
    if(result.store_prompt)result.text[0]='S';
    return result;
  }

 private:
  static char letter_value(uint8_t segment) {
    switch (segment) {
      case 0x00: return ' ';
      case 0x40: return '-';
      case 0x79: return 'E';
      case 0x50: return 'r';
      case 0x31: return 'T';
      case 0x76: return 'H';
      case 0x5C: return 'o';
      case 0x78: return 't';
      default: return '?';
    }
  }
  static int digit_value(uint8_t segment) {
    constexpr std::array<uint8_t, 10> digits{0x3F, 0x06, 0x5B, 0x4F, 0x66,
                                            0x6D, 0x7D, 0x07, 0x7F, 0x6F};
    for (size_t i = 0; i < digits.size(); ++i)
      if (digits[i] == segment) return static_cast<int>(i);
    return -1;
  }
  std::array<uint8_t, 6> frame_{};
  size_t size_{0};
};
}  // namespace standing_desk
