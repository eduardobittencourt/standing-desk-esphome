#pragma once
#include "control_guard.h"
#include "keyboard_bridge.h"
#include <optional>

namespace standing_desk {
// One owner of TX/KEY. Local idle frames never cancel a remote command.
class DeskCoordinator {
 public:
  using Power=KeyboardBridge::Power;
  void begin(uint32_t now) {
    manual_=KeyboardBridge{};remote_=ControlGuard{};
    manual_.set_mode(KeyboardBridge::Mode::Keys,now);
    linked_=false;fault_=false;was_local_=false;seen_local_stop_=false;
    height_=NAN;direction_=0;display_bad_=false;probe_active_=false;
    keyboard_locked_=false;await_local_release_=false;
    after_wake_.reset();
  }
  void context(uint32_t now,bool online,Power power) {
    online_=online;power_=power;
    if(!online_ || power_!=Power::On) {after_wake_.reset();remote_.disable(now);}
    if((!online_ || power_!=Power::On) && manual_.remote_native_active())manual_.stop(now);
    if(power_==Power::Off) {manual_.stop(now);linked_=false;probe_active_=false;}
    track_local_release(now);
  }
  // Only on boot with the current shared desk/ESP supply: bounded idle traffic
  // establishes feedback even when both sides stopped talking during reset.
  void start_link_probe(uint32_t now) {
    if(manual_.mode()!=KeyboardBridge::Mode::Keys)return;
    manual_.stop(now);remote_.disable(now);probe_active_=true;probe_since_=now;
  }
  bool probing() const {return probe_active_;}
  bool transmit(uint32_t now) const {return (probe_active_ && power_!=Power::Off) || manual_.transmit(now,power_);}
  void link_started(uint32_t now) {
    linked_=true;manual_.link_started(now);remote_.disable(now);
  }
  void link_stopped(uint32_t now) {
    after_wake_.reset();
    linked_=false;manual_.stop(now);remote_.disable(now);probe_active_=false;
  }
  void keyboard(uint32_t now,const std::array<uint8_t,5> &f) {
    if(f[0]!=0xA5 || f[1]!=0 || f[3]!=1 || static_cast<uint8_t>(f[1]+f[2]+f[3])!=f[4]) return;
    if(keyboard_locked_ || (await_local_release_ && f[2]!=0)) {manual_.record_input(now,f);return;}
    await_local_release_=false;
    if(probe_active_) {manual_.record_input(now,f);manual_.stop(now);return;}
    if(fault_) {manual_.record_input(now,f);manual_.stop(now);return;}
    if(f[2]!=0 && (remote_.busy() || after_wake_)) {
      // Consume the takeover press: stop first, release and press again to move.
      after_wake_.reset();
      remote_.stop(now);manual_.stop(now);
    }
    manual_.keyboard(now,f);
    if(fault_ || !linked_ || !transmit(now)) manual_.stop(now);
    track_local_release(now);
  }
  void controller(uint32_t now,const Display &d) {
    manual_.controller(now,d);
    display_bad_=!d.locked && !d.blank && !d.store_prompt && !valid_height(d.height_cm);
    if(valid_height(d.height_cm) && !manual_.ui_active()) {
      if(valid_height(height_) && std::fabs(d.height_cm-height_)>.04f) {
        direction_=d.height_cm>height_?1:-1;direction_at_=now;
      }
      height_=d.height_cm;
    }
    auto remote_display=d;
    if(manual_.ui_active())remote_display.height_cm=NAN;
    remote_.observe(now,remote_display);check_fault(now);track_local_release(now);
    if(after_wake_ && !d.blank && (d.locked || d.store_prompt || !valid_height(d.height_cm))) {
      after_wake_.reset();remote_.stop(now);
    }
  }
  void tick(uint32_t now) {
    if(probe_active_ && (manual_.controller_recent(now) || now-probe_since_>=1500)) {
      probe_active_=false;manual_.stop(now);remote_.disable(now);
    }
    manual_.tick(now);
    track_local_release(now);
    if(!transmit(now) || (!linked_ && !probe_active_)) {link_stopped(now);return;}
    if(!probe_active_ && online_ && power_==Power::On) {
      if(!remote_.enabled()) remote_.enable(now,true);
      remote_.tick(now);remote_.recover_feedback(now);
    } else remote_.disable(now);
    check_fault(now);
    resume_after_wake(now);
  }
  void stop(uint32_t now) {after_wake_.reset();probe_active_=false;manual_.stop(now);remote_.stop(now);track_local_release(now);}
  void set_keyboard_locked(uint32_t now,bool locked) {
    if(keyboard_locked_==locked)return;
    keyboard_locked_=locked;
    await_local_release_=true;
    if(locked)manual_.stop_local(now);
    track_local_release(now);
  }
  bool keyboard_locked() const {return keyboard_locked_;}
  bool remote_ready(uint32_t now) const {
    return linked_ && !probe_active_ && !fault_ && online_ && power_==Power::On && manual_.remote_ready(now,keyboard_locked_) &&
           (!seen_local_stop_ || now-local_stop_at_>=ControlGuard::COOLDOWN_MS);
  }
  bool move(uint32_t now,bool up,uint32_t duration) {
    tick(now);return !after_wake_ && remote_ready(now) && remote_.move(now,up,duration);
  }
  bool wake_display(uint32_t now) {tick(now);return !after_wake_ && remote_ready(now) && remote_.wake_display(now);}
  bool start_target(uint32_t now,float height) {
    tick(now);
    if(after_wake_ || !valid_height(height) || !remote_ready(now))return false;
    if(remote_.screen()==ControlGuard::Screen::Blank)return wake_for(now,{now,height,0});
    return remote_.start_target(now,height);
  }
  bool recall_memory(uint32_t now,uint8_t slot) {
    tick(now);
    if(after_wake_ || (slot!=2 && slot!=4 && slot!=8) || !remote_ready(now))return false;
    if(remote_.screen()==ControlGuard::Screen::Blank)return wake_for(now,{now,NAN,slot});
    return remote_.ready(now) && !remote_.busy() && manual_.recall_memory(now,slot,keyboard_locked_);
  }
  uint8_t key() const {
    if(!linked_ || probe_active_)return 0;
    if(manual_.cancel_pending())return manual_.key();
    return fault_?0:manual_.key()!=0?manual_.key():remote_.key();
  }
  bool local_active() const {return linked_ && !fault_ && manual_.key()!=0;}
  bool target_active() const {return remote_.target_active();}
  unsigned adjustments() const {return remote_.adjustments();}
  const char *target_status() const {return remote_.target_status();}
  bool feedback(uint32_t now) const {return manual_.controller_recent(now);}
  bool keyboard_recent(uint32_t now) const {return manual_.keyboard_recent(now);}
  bool ui_active() const {return manual_.ui_active();}
  bool native_active() const {return manual_.native_active();}
  float height() const {return height_;}
  bool problem(uint32_t now) const {return fault_ || (feedback(now) && display_bad_);}
  int direction(uint32_t now) const {
    if(!feedback(now))return 0;
    if(key()==0x20)return 1;
    if(key()==0x40)return -1;
    return now-direction_at_<500?direction_:0;
  }
  const char *bridge_status(uint32_t now) const {return manual_.status(now);}
  const char *status(uint32_t now) const {
    if(fault_)return "Falha de seguranca: confira a mesa e use Reconectar";
    if(!linked_)return "Aguardando energia e teclado";
    if(local_active() || manual_.native_active())return manual_.status(now);
    if(!online_ || power_!=Power::On)return "Teclado local; HA indisponivel";
    if(after_wake_)return "Aguardando altura apos acordar o visor";
    if(!manual_.remote_ready(now,keyboard_locked_))return manual_.status(now);
    if(seen_local_stop_ && now-local_stop_at_<ControlGuard::COOLDOWN_MS)return "Aguarde a parada";
    return remote_.status(now);
  }
 private:
  static constexpr uint32_t WAKE_TIMEOUT_MS=2000;
  struct WakeRequest {
    uint32_t started_at;
    float target;
    uint8_t memory_slot;  // Zero for a height target.
  };
  bool wake_for(uint32_t now,WakeRequest request) {
    if(!remote_.wake_display(now))return false;
    after_wake_=request;
    return true;
  }
  void resume_after_wake(uint32_t now) {
    if(!after_wake_)return;
    if(now-after_wake_->started_at>=WAKE_TIMEOUT_MS || !remote_.feedback(now) || !remote_ready(now)) {
      after_wake_.reset();remote_.stop(now);return;
    }
    if(remote_.screen()!=ControlGuard::Screen::Numeric || !remote_.ready(now) || remote_.busy())return;
    const auto request=*after_wake_;
    after_wake_.reset();
    if(request.memory_slot)manual_.recall_memory(now,request.memory_slot,keyboard_locked_);
    else remote_.start_target(now,request.target);
  }
  void track_local_release(uint32_t now) {
    const bool active=manual_.key()!=0;
    if(was_local_ && !active) {seen_local_stop_=true;local_stop_at_=now;}
    was_local_=active;
  }
  void check_fault(uint32_t now) {
    if(manual_.faulted() || remote_.hard_fault())fault_=true;
    if(fault_)stop(now);
  }
  KeyboardBridge manual_;
  ControlGuard remote_;
  std::optional<WakeRequest> after_wake_;
  bool online_{false},linked_{false},fault_{false};
  bool was_local_{false},seen_local_stop_{false};
  uint32_t local_stop_at_{0};
  float height_{NAN};int direction_{0};uint32_t direction_at_{0};
  bool display_bad_{false};
  bool keyboard_locked_{false},await_local_release_{false};
  bool probe_active_{false};uint32_t probe_since_{0};
  Power power_{Power::Unknown};
};
inline DeskCoordinator &desk(){static DeskCoordinator instance;return instance;}
}
