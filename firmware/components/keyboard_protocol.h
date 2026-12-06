#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
namespace standing_desk {
// Diagnostic parser only. A valid checksum is NOT permission to forward a command.
class KeyboardParser {
 public:
  bool feed(uint8_t byte) {
    if(size_==0 && byte!=0xA5) return false;
    frame_[size_++]=byte;
    if(size_!=frame_.size()) return false;
    const uint8_t sum=frame_[1]+frame_[2]+frame_[3];
    if(sum==frame_[4]) {size_=0;++valid_;return true;}
    ++bad_;size_=0;
    for(size_t i=1;i<frame_.size();++i) {
      if(frame_[i]!=0xA5) continue;
      size_=frame_.size()-i;
      for(size_t j=0;j<size_;++j)frame_[j]=frame_[i+j];
      break;
    }
    return false;
  }
  const std::array<uint8_t,5> &frame() const {return frame_;}
  uint32_t valid() const {return valid_;}
  uint32_t bad() const {return bad_;}
 private:
  std::array<uint8_t,5> frame_{};
  size_t size_{0};uint32_t valid_{0},bad_{0};
};
inline KeyboardParser &keyboard_parser(){static KeyboardParser instance;return instance;}
}
