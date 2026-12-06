#pragma once
#include "desk_protocol.h"
#include "desk_limits.h"
#include <array>
#include <cmath>
#include <cstdint>
namespace standing_desk {
// Native recall is operator initiated. Writing memories and T remain blocked.
class KeyboardBridge {
 public:
  enum class Mode { Capture, Idle, Keys };
  enum class Power { Unknown, Off, On };
  enum class Ui { None, Store, Timer };
  static constexpr uint32_t INPUT_MS=150, DISPLAY_MS=300, NORMAL_MS=500;
  void set_mode(Mode mode,uint32_t now) {
    mode_=mode;stop(now);ui_=Ui::None;fault_=false;reason_="Aguardando repouso do teclado";
  }
  Mode mode() const {return mode_;}
  void stop(uint32_t now) {
    if(recall_)cancel_recall(now,0x20);
    key_=0;remote_press_=0;released_=false;m_pending_=false;
  }
  void stop_local(uint32_t now) {
    if(!remote_native_active())stop(now);
  }
  void link_started(uint32_t now) {stop(now);}
  bool record_input(uint32_t now,const std::array<uint8_t,5> &f) {
    if(f[0]!=0xA5 || f[1]!=0 || f[3]!=1 || static_cast<uint8_t>(f[1]+f[2]+f[3])!=f[4])return false;
    seen_keyboard_=true;keyboard_at_=now;last_received_=f[2];
    return true;
  }
  void keyboard(uint32_t now,const std::array<uint8_t,5> &f) {
    if(!record_input(now,f))return;
    if(f[2]==0) {key_=0;released_=true;return;}
    if(mode_!=Mode::Keys) return;
    tick(now);
    // Any physical press takes over a HA recall by stopping first.
    if(remote_native_active()) {cancel_recall(now,f[2]==0x40?0x40:0x20);return;}
    const bool slot=f[2]==2 || f[2]==4 || f[2]==8;
    if(stopping_recall_ || cancel_key_!=0) {key_=0;released_=false;return;}
    if(recall_) {
      if(key_==f[2] && f[2]==recall_slot_)return;
      if(!released_)return;
      if(!slot) {
        cancel_recall(now,f[2]==0x40?0x40:0x20);return;
      }
      // Another physical memory press goes to the native controller, like the original keypad.
      recall_=false;key_=0;
    }
    if(f[2]!=1 && f[2]!=0x20 && f[2]!=0x40 && !slot) {block(now,"Tecla ainda nao liberada");return;}
    if(key_!=0) {
      if(key_!=f[2]) block(now,"Solte as teclas antes de trocar o sentido");
      return;
    }
    if(!released_ || fault_) return;
    if(ui_!=Ui::None) {
      key_=0;released_=false;reason_="Gravacao bloqueada: aguarde voltar a altura";return;
    }
    if(!controller_ready(now)) {block(now,"Aguardando resposta normal da controladora");return;}
    if(f[2]!=1 && (!numeric_ || !valid_height(height_))) {block(now,"Destrave e confira a altura");return;}
    if((f[2]==0x20 && height_>=MAX_HEIGHT_CM) || (f[2]==0x40 && height_<=MIN_HEIGHT_CM)) {block(now,"Limite de altura");return;}
    if(slot && !valid_height(height_)) {block(now,"Altura fora da faixa de uso");return;}
    key_=f[2];started_=now;released_=false;start_locked_=locked_;start_blank_=blank_;peak_=height_;
    if(key_==1 && numeric_) {m_pending_=true;m_at_=now;}
    if(slot) {
      remote_recall_=false;
      recall_=true;recall_slot_=f[2];recall_at_=changed_at_=now;
      recall_steps_=0;recall_preview_=false;
    }
    if(key_==0x10) {ui_=Ui::Timer;ui_since_=ui_at_=now;ui_seen_=false;normal_=numeric_=false;}
    reason_="Tecla encaminhada";
  }
  void controller(uint32_t now,const Display &d) {
    const float previous=height_;
    seen_controller_=true;controller_at_=now;
    store_prompt_=d.store_prompt;
    if(d.store_prompt && (ui_==Ui::Store || (m_pending_ && now-m_at_<=1000))) {
      if(ui_!=Ui::Store) {
        ui_=Ui::Store;ui_since_=ui_at_=now;store_sent_=false;released_=false;
      }
      m_pending_=false;ui_seen_=true;
    }
    if(ui_!=Ui::None) {
      // While learning T replies, no unclassified UI value is treated as height.
      // Errors still abort. No motor key can be sent within this bounded session.
      if(d.text.find('E')!=std::string::npos || d.text.find('r')!=std::string::npos) {
        block(now,"Erro na configuracao: use Reconectar",true);normal_=numeric_=false;return;
      }
      const bool height=std::isfinite(d.height_cm) && d.height_cm>=40 && d.height_cm<=150 &&
                        std::fabs(d.height_cm-height_)<=2;
      const bool elapsed=ui_!=Ui::Timer || now-ui_at_>=8000;
      if(elapsed && (d.locked || height) && (ui_seen_ || now-ui_at_>=1000)) {
        ui_=Ui::None;normal_=false;
        if(key_!=0) {key_=0;released_=false;}
      } else {
        if(!d.blank && !height && !d.locked)ui_seen_=true;
        normal_=numeric_=false;return;
      }
    }
    const bool normal=d.locked || d.blank || std::isfinite(d.height_cm);
    if(normal && !normal_) normal_since_=now;
    normal_=normal;locked_=d.locked;blank_=d.blank;numeric_=std::isfinite(d.height_cm);
    if(numeric_) {
      height_=d.height_cm;
      if(!std::isfinite(previous) || std::fabs(height_-previous)>.04f) {
        changed_at_=now;
        if(recall_) {
          if(std::isfinite(previous) && std::fabs(height_-previous)<=2) {
            if(recall_steps_<255)++recall_steps_;
            if(recall_steps_>=2)recall_preview_=false;
          } else {recall_preview_=true;recall_steps_=0;}
        }
      }
    }
    if(recall_) {
      if(!numeric_ || !valid_height(height_)) {
        cancel_recall(now,0x20);fault_=true;reason_="Memoria sem altura valida: confira a mesa";
      }
      return;
    }
    if(stopping_recall_)return;
    if(key_==0) return;
    if(!normal_) {block(now,"Erro no visor: reconecte a ponte",true);return;}
    if(key_==1) {
      if((start_blank_ && !blank_) || locked_!=start_locked_ || (!start_blank_ && blank_)) block(now,"Solte M");
      return;
    }
    if(!numeric_) {block(now,"Mesa travada: solte as teclas");return;}
    if(!valid_height(height_)) {block(now,"Altura fora da faixa: confira a mesa",true);return;}
    if(std::fabs(height_-previous)>2 || (key_==0x20 && height_<peak_-.3f) ||
       (key_==0x40 && height_>peak_+.3f)) {
      block(now,"Movimento inesperado: reconecte a ponte",true);return;
    }
    if(key_==0x20 && height_>peak_) peak_=height_;
    if(key_==0x40 && height_<peak_) peak_=height_;
    if((key_==0x20 && height_>=MAX_HEIGHT_CM) || (key_==0x40 && height_<=MIN_HEIGHT_CM)) block(now,"Limite de altura");
  }
  void tick(uint32_t now) {
    if(remote_press_!=0 && now-recall_at_>=100)remote_press_=0;
    if(cancel_key_!=0 && now-cancel_at_>=100)cancel_key_=0;
    if(recall_) {
      if((!remote_recall_ && !keyboard_recent(now)) || !controller_recent(now)) {
        cancel_recall(now,0x20);fault_=true;reason_="Memoria cancelada: comunicacao perdida";
      } else if(now-recall_at_>=TRAVEL_TOTAL_MS) {
        if(numeric_ && now-changed_at_>=1000)recall_=false;
        else {cancel_recall(now,0x20);fault_=true;reason_="Tempo limite da memoria";}
      } else if(now-recall_at_>=1200 && now-changed_at_>=750 &&
                (recall_steps_>=2 || (!recall_preview_ && now-recall_at_>=2200)))recall_=false;
    }
    if(stopping_recall_ && cancel_key_==0 && controller_recent(now) && numeric_ && now-changed_at_>=500)stopping_recall_=false;
    if(ui_!=Ui::None && (now-ui_at_>=12000 || now-ui_since_>=30000)) {
      block(now,"Configuracao demorou: use Reconectar",true);return;
    }
    if(key_==0) return;
    if(!keyboard_recent(now,INPUT_MS)) {block(now,"Pacotes do teclado ausentes: solte as teclas");return;}
    if(!seen_controller_ || now-controller_at_>DISPLAY_MS) {block(now,"Resposta da controladora ausente: solte as teclas");return;}
    if((key_==0x10 || key_==2 || key_==4 || key_==8) && now-started_>=750) {
      key_=0;released_=false;reason_="Solte a tecla";return;
    }
    if(now-started_ >= (key_==1 ? 3500u : TRAVEL_MS)) block(now,"Tempo limite: solte as teclas");
  }
  bool transmit(uint32_t now,Power power) const {
    if(mode_==Mode::Capture || power==Power::Off) return false;
    return cancel_key_!=0 || power==Power::On || keyboard_recent(now,300) || controller_recent(now);
  }
  bool keyboard_recent(uint32_t now,uint32_t timeout=INPUT_MS) const {return seen_keyboard_ && now-keyboard_at_<=timeout;}
  bool controller_recent(uint32_t now) const {return seen_controller_ && now-controller_at_<=DISPLAY_MS;}
  bool controller_ready(uint32_t now) const {return controller_recent(now) && normal_ && now-normal_since_>=NORMAL_MS;}
  uint8_t key() const {return mode_==Mode::Keys ? (cancel_key_!=0?cancel_key_:remote_press_!=0?remote_press_:key_) : 0;}
  uint8_t last_received() const {return last_received_;}
  bool faulted() const {return fault_;}
  bool ui_active() const {return ui_!=Ui::None;}
  bool native_active() const {return recall_ || stopping_recall_ || cancel_key_!=0;}
  bool remote_native_active() const {return remote_recall_ && recall_;}
  bool recall_memory(uint32_t now,uint8_t slot,bool keyboard_locked) {
    if((slot!=2 && slot!=4 && slot!=8) || !remote_ready(now,keyboard_locked) || !numeric_ || !valid_height(height_))return false;
    // Independent of keypad idle frames; bounded press, never a synthetic heartbeat.
    remote_recall_=recall_=true;remote_press_=recall_slot_=slot;
    recall_at_=changed_at_=now;recall_steps_=0;recall_preview_=false;
    key_=0;released_=false;return true;
  }
  bool cancel_pending() const {return cancel_key_!=0;}
  bool remote_ready(uint32_t now,bool keyboard_locked) const {
    // Idle packets stop in standby and need not resume when HA wakes the display.
    // A held physical key only blocks HA when the physical keyboard is enabled.
    // Physical held keys retain their independent INPUT_MS deadman in tick().
    return mode_==Mode::Keys && ui_==Ui::None && !native_active() && !fault_ && key_==0 &&
           (keyboard_locked || last_received_==0) &&
           controller_ready(now);
  }
  const char *status(uint32_t now) const {
    if(mode_==Mode::Capture)return "Captura: saidas desligadas";
    if(mode_==Mode::Idle)return "Repouso: teclas bloqueadas";
    if(fault_)return reason_;
    if(stopping_recall_ || cancel_key_!=0)return "Parando memoria";
    if(recall_)return recall_slot_==2?"Memoria 1 em execucao":recall_slot_==4?"Memoria 2 em execucao":"Memoria 3 em execucao";
    if(key_==1)return "Encaminhando M";
    if(key_==0x20)return "Encaminhando subir";
    if(key_==0x40)return "Encaminhando descer";
    if(ui_==Ui::Store)return "Gravacao bloqueada: aguarde voltar a altura";
    if(ui_==Ui::Timer)return "Timer no teclado; aguardando retorno da altura";
    if(!keyboard_recent(now))return "Aguardando pacotes do teclado";
    if(!controller_ready(now))return "Aguardando resposta normal da controladora";
    if(!released_)return reason_;
    if(blank_)return "Visor apagado: toque em M para acordar";
    return "Teclado pronto: M, setas e memorias";
  }
 private:
  void cancel_recall(uint32_t now,uint8_t arrow) {
    recall_=false;remote_press_=0;stopping_recall_=true;cancel_key_=arrow;cancel_at_=now;key_=0;released_=false;
  }
  void block(uint32_t now,const char *reason,bool latch=false) {stop(now);reason_=reason;fault_=fault_||latch;}
  Mode mode_{Mode::Capture};
  bool seen_keyboard_{false},seen_controller_{false},normal_{false},numeric_{false},locked_{false};
  bool released_{false},fault_{false},start_locked_{false},blank_{false},start_blank_{false};
  Ui ui_{Ui::None};
  bool m_pending_{false},ui_seen_{false},store_prompt_{false},store_sent_{false};
  uint32_t m_at_{0},ui_at_{0},ui_since_{0};
  uint32_t keyboard_at_{0},controller_at_{0},normal_since_{0},started_{0};
  uint8_t key_{0},last_received_{0};float height_{NAN},peak_{NAN};
  bool recall_{false},stopping_recall_{false},recall_preview_{false};
  bool remote_recall_{false};uint8_t remote_press_{0};
  uint8_t recall_slot_{0},recall_steps_{0},cancel_key_{0};
  uint32_t recall_at_{0},changed_at_{0},cancel_at_{0};
  const char *reason_{"Aguardando repouso do teclado"};
};
inline KeyboardBridge &keyboard_bridge(){static KeyboardBridge instance;return instance;}
}
