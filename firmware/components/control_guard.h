#pragma once
#include "desk_protocol.h"
#include "desk_limits.h"
#include <cmath>
#include <cstdint>

namespace standing_desk {
// No command is queued. All deadlines use unsigned elapsed time (millis wrap safe).
class ControlGuard {
 public:
  static constexpr uint32_t SETTLE_MS=1200, STABLE_MS=500, SESSION_MS=600000;
  static constexpr uint32_t FRESH_MS=300, LOST_MS=1000, COOLDOWN_MS=350;
  static constexpr uint32_t WAKE_PULSE_MS=200;
  static constexpr float MIN_CM=MIN_HEIGHT_CM, MAX_CM=MAX_HEIGHT_CM;
  static constexpr uint32_t TARGET_MAX_MS=TRAVEL_TOTAL_MS, PROGRESS_MS=5000, TARGET_ON_MS=TRAVEL_MS;
  static constexpr float TARGET_TOLERANCE=.1005f;
  enum class TargetResult { None, Running, Reached, Cancelled, Timeout, NoProgress, Overshoot, Near };
  enum class Screen { Unknown, Locked, Numeric, Blank, Store, Invalid };
  enum class Fault { None, Feedback, Display, Direction };
  void enable(uint32_t now,bool persistent=false) {
    *this=ControlGuard{};
    enabled_=true; persistent_=persistent; since_=screen_since_=last_stop_=now;
  }
  void disable(uint32_t now) { stop(now); enabled_=false; }
  void stop(uint32_t now) {
    if(target_active_) finish_target(now,TargetResult::Cancelled);
    else release(now);
  }
  void observe(uint32_t now,const Display &d) {
    const float previous_height=height_;
    const bool gap=!seen_ || now-last_frame_>60;
    seen_=true; last_frame_=now;
    auto screen=d.locked ? Screen::Locked : std::isfinite(d.height_cm) ? Screen::Numeric : d.blank ? Screen::Blank : d.store_prompt ? Screen::Store : Screen::Invalid;
    if(screen!=screen_ || gap) {screen_=screen;screen_since_=now;normal_frames_=0;}
    if(screen==Screen::Invalid)normal_frames_=0;
    else if(normal_frames_<255)++normal_frames_;
    if(screen==Screen::Numeric) {
      if(!std::isfinite(height_) || std::fabs(d.height_cm-height_)>.04f)height_changed_=now;
      height_=d.height_cm;
    }
    if(key_==0x01) {
      if(screen==Screen::Numeric || screen==Screen::Locked) release(now);
      else if(screen==Screen::Invalid || screen==Screen::Store) fail(now,Fault::Display);
    }
    if(moving()) {
      if(screen!=Screen::Numeric) fail(now,Fault::Display);
      else if((key_==0x20 && height_<start_height_-.3f) ||
              (key_==0x40 && height_>start_height_+.3f) ||
              (target_active_ ? std::fabs(height_-previous_height)>2.0f : std::fabs(height_-start_height_)>5.0f))
        fail(now,Fault::Direction);
      else if(!valid_height(height_))fail(now,Fault::Direction);
      else if((key_==0x20 && height_>=MAX_CM) || (key_==0x40 && height_<=MIN_CM)) {
        if(target_active_)finish_target(now,std::fabs(target_-height_)<=TARGET_TOLERANCE?TargetResult::Reached:TargetResult::Overshoot);
        else release(now);
      }
    }
    if(target_active_) {
      if(screen!=Screen::Numeric) {fail(now,Fault::Display);return;}
      const float progress=target_up_ ? height_-progress_height_ : progress_height_-height_;
      if(progress<-.3f) {fail(now,Fault::Direction);return;}
      if(progress>=.09f) {progress_height_=height_;progress_since_=now;}
      const uint32_t sample_ms=now-speed_sample_at_;
      if(!target_stopping_ && sample_ms>=100) {
        const float advance=target_up_ ? height_-speed_sample_height_ : speed_sample_height_-height_;
        estimated_speed_=advance*1000.0f/static_cast<float>(sample_ms);
        speed_sample_at_=now;speed_sample_height_=height_;
      }
      const float remaining=target_up_ ? target_-height_ : height_-target_;
      float stopping_margin=estimated_speed_*(target_up_?.22f:.25f);
      if(stopping_margin<.15f) stopping_margin=.15f;
      if(stopping_margin>1.2f) stopping_margin=1.2f;
      if(!target_stopping_ && ((!fine_phase_ && remaining<=stopping_margin) || (fine_phase_ && remaining<=.02f))) {
        release(now);target_stopping_=true;
      }
    }
  }
  void tick(uint32_t now) {
    if(!enabled_) return;
    if(!persistent_ && now-since_>=SESSION_MS) {disable(now);return;}
    if((!seen_ && now-since_>LOST_MS) || (seen_ && now-last_frame_>LOST_MS)) fail(now,Fault::Feedback);
    if(key_!=0 && (!seen_ || now-last_frame_>FRESH_MS)) fail(now,Fault::Feedback);
    // Target commands have a single hard deadline, never restart after a release.
    if(key_!=0 && now-action_since_>=duration_) {
      if(target_active_ && fine_phase_) {release(now);target_stopping_=true;}
      else if(target_active_) finish_target(now,TargetResult::Timeout);
      else release(now);
    }
    if(target_active_) {
      if(!seen_ || now-last_frame_>FRESH_MS) {fail(now,Fault::Feedback);return;}
      if(screen_!=Screen::Numeric) {fail(now,Fault::Display);return;}
      const uint32_t running=moving() ? now-action_since_ : 0;
      if(now-target_since_>=TARGET_MAX_MS || target_on_ms_+running>=TARGET_ON_MS) {
        finish_target(now,TargetResult::Timeout);return;
      }
      if(target_stopping_) {
        if(now-last_stop_>=COOLDOWN_MS && now-height_changed_>=400) {
          const float remaining=target_up_ ? target_-height_ : height_-target_;
          if(std::fabs(remaining)<=TARGET_TOLERANCE)finish_target(now,TargetResult::Reached);
          else if(std::fabs(target_-height_)<=(height_>=100 && target_>=100?1.01f:.61f) && corrections_<5 &&
                  now-target_since_<TARGET_MAX_MS-1000 && target_on_ms_<TARGET_ON_MS-300)start_trim(now);
          else finish_target(now,remaining<0 ? TargetResult::Overshoot : TargetResult::Near);
        }
        return;
      }
      if(now-progress_since_>=PROGRESS_MS) {finish_target(now,TargetResult::NoProgress);return;}
    }
  }
  bool ready(uint32_t now) const {
    return enabled_ && fault_==Fault::None && seen_ && now-last_frame_<=FRESH_MS &&
           now-since_>=SETTLE_MS && now-screen_since_>=STABLE_MS && normal_frames_>=24 &&
           (screen_!=Screen::Numeric || now-height_changed_>=350) &&
           (screen_==Screen::Numeric || screen_==Screen::Locked || screen_==Screen::Blank);
  }
  // Recover only the idle link. A cancelled action/target is never restarted.
  bool recover_feedback(uint32_t now) {
    if(!enabled_ || !persistent_ || fault_!=Fault::Feedback) return false;
    if(!feedback(now) || (screen_!=Screen::Numeric && screen_!=Screen::Locked && screen_!=Screen::Blank)) {
      recovering_=false;return false;
    }
    if(!recovering_) {recovering_=true;recovery_since_=now;return false;}
    if(now-recovery_since_<STABLE_MS) return false;
    fault_=Fault::None;recovering_=false;return true;
  }
  bool move(uint32_t now,bool up,uint32_t duration) {
    tick(now);
    if(busy()) return false;
    return move_step(now,up,duration);
  }
  bool start_target(uint32_t now,float target) {
    tick(now);
    target=normalize_height(target);
    if(!std::isfinite(target) || busy() || !ready(now) ||
       screen_!=Screen::Numeric || now-last_stop_<COOLDOWN_MS ||
       !valid_height(height_)) return false;
    corrections_=0;fine_phase_=false;
    target_=target;target_up_=target>height_;target_since_=progress_since_=now;
    progress_height_=height_;target_on_ms_=0;
    speed_sample_at_=now;speed_sample_height_=height_;estimated_speed_=0;target_stopping_=false;
    if(std::fabs(target-height_)<=TARGET_TOLERANCE) {target_result_=TargetResult::Reached;return true;}
    target_active_=true;target_result_=TargetResult::Running;
    if(std::fabs(target-height_)<=.35f)start_trim(now);
    else {key_=target_up_?0x20:0x40;action_since_=now;duration_=TARGET_ON_MS;start_height_=height_;}
    return true;
  }
  bool target_active() const {return target_active_;}
  unsigned adjustments() const {return corrections_;}
  float target() const {return target_;}
  TargetResult target_result() const {return target_result_;}
  const char *target_status() const {
    switch(target_result_) {
      case TargetResult::None:return "Sem percurso";
      case TargetResult::Running:return target_stopping_ ? "Aguardando parada" : fine_phase_ ? "Ajustando altura" : "Indo para altura";
      case TargetResult::Reached:return "Altura atingida";
      case TargetResult::Cancelled:return "Percurso cancelado";
      case TargetResult::Timeout:return "Tempo limite: confira a mesa";
      case TargetResult::NoProgress:return "Sem progresso: confira a mesa";
      case TargetResult::Overshoot:return "Alvo ultrapassado: confira a altura";
      case TargetResult::Near:return "Parada antes do alvo: confira a altura";
    }
    return "Sem percurso";
  }
 private:
  void start_trim(uint32_t now) {
    ++corrections_;fine_phase_=true;target_stopping_=false;target_up_=target_>height_;
    key_=target_up_?0x20:0x40;action_since_=now;duration_=100;
    start_height_=height_;progress_height_=height_;progress_since_=now;
    speed_sample_at_=now;speed_sample_height_=height_;estimated_speed_=0;
  }
  bool move_step(uint32_t now,bool up,uint32_t duration) {
    if(!ready(now) || screen_!=Screen::Numeric || key_!=0 || now-last_stop_<COOLDOWN_MS ||
       (!(duration>=40 && duration<=200 && duration%20==0) && duration!=500 && duration!=1000) || !valid_height(height_) ||
       (up && height_>=MAX_CM) || (!up && height_<=MIN_CM)) return false;
    key_=up?0x20:0x40;action_since_=now;duration_=duration;start_height_=height_;return true;
  }
 public:
  bool wake_display(uint32_t now) {
    tick(now);
    if(busy() || !ready(now) || now-last_stop_<COOLDOWN_MS)return false;
    if(screen_==Screen::Numeric)return true;
    if(screen_!=Screen::Blank)return false;
    key_=0x01;action_since_=now;duration_=WAKE_PULSE_MS;return true;
  }
  bool busy() const {return key_!=0 || target_active_;}
  bool enabled() const {return enabled_;}
  bool hard_fault() const {return fault_==Fault::Display || fault_==Fault::Direction;}
  bool moving() const {return key_==0x20 || key_==0x40;}
  uint8_t key() const {return key_;}
  Screen screen() const {return screen_;}
  bool feedback(uint32_t now) const {return seen_ && now-last_frame_<=FRESH_MS;}
  const char *status(uint32_t now) const {
    if(!enabled_) return "Controle desligado";
    if(fault_==Fault::Feedback) return "Sem resposta: aguardando recuperacao";
    if(fault_==Fault::Display) return "Erro no visor: use Reconectar";
    if(fault_==Fault::Direction) return "Movimento inesperado: confira a mesa";
    if(target_active_) return "Indo para altura";
    if(key_==0x01) return "Acordando visor";
    if(key_==0x20) return "Subindo";
    if(key_==0x40) return "Descendo";
    if(screen_==Screen::Invalid) return "Aguardando visor sem erro";
    if(!ready(now)) return "Estabilizando comunicacao";
    if(now-last_stop_<COOLDOWN_MS) return "Aguarde a parada";
    if(screen_==Screen::Locked) return "Trava da controladora ativa";
    if(screen_==Screen::Blank) return "Visor apagado: toque em Acordar visor";
    return "Pronta";
  }
 private:
  void release(uint32_t now) {
    if(key_==0) return;
    if(target_active_ && moving()) target_on_ms_+=now-action_since_;
    key_=0;last_stop_=now;
  }
  void finish_target(uint32_t now,TargetResult result) {
    release(now);target_active_=false;target_stopping_=false;target_result_=result;
  }
  void fail(uint32_t now,Fault fault) {stop(now);if(fault_==Fault::None)fault_=fault;}
  bool target_active_{false},target_up_{false},target_stopping_{false},fine_phase_{false};
  unsigned corrections_{0};
  TargetResult target_result_{TargetResult::None};
  float target_{NAN},progress_height_{NAN};
  float speed_sample_height_{NAN},estimated_speed_{0};
  uint32_t speed_sample_at_{0};
  uint32_t target_since_{0},progress_since_{0},target_on_ms_{0};
  bool enabled_{false},seen_{false},persistent_{false},recovering_{false};
  uint32_t recovery_since_{0},height_changed_{0};
  uint8_t normal_frames_{0};
  Screen screen_{Screen::Unknown};Fault fault_{Fault::None};
  uint8_t key_{0};float height_{NAN},start_height_{NAN};
  uint32_t since_{0},screen_since_{0},last_frame_{0},last_stop_{0},action_since_{0},duration_{0};
};
inline ControlGuard &control() { static ControlGuard instance; return instance; }
}
