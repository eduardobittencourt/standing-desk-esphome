#include "desk_coordinator.h"
#include "tx_test.h"

#include <cassert>
#include <iostream>

using standing_desk::DeskCoordinator;
using standing_desk::Display;
using standing_desk::keyboard_frame;

namespace {
constexpr uint32_t READY_AT = 1400;
constexpr uint8_t IDLE = 0x00, M = 0x01, MEMORY = 0x02, UP = 0x20, DOWN = 0x40;

Display height() {
  Display display;
  display.height_cm = 75;
  return display;
}

Display standby() {
  Display display;
  display.blank = true;
  return display;
}

void feedback(DeskCoordinator &desk, uint32_t from, uint32_t through, const Display &display = height()) {
  for (uint32_t now = from; now <= through; now += 10) {
    desk.controller(now, display);
    desk.tick(now);
  }
}

void press(DeskCoordinator &desk, uint32_t now, uint8_t key) {
  desk.keyboard(now, keyboard_frame(key));
}

DeskCoordinator ready(bool locked = false) {
  DeskCoordinator desk;
  desk.begin(0);
  desk.set_keyboard_locked(0, locked);
  desk.start_link_probe(0);
  assert(desk.transmit(0));
  desk.link_started(1);
  press(desk, 2, UP);
  assert(desk.key() == IDLE);
  desk.context(9, true, DeskCoordinator::Power::On);
  feedback(desk, 10, READY_AT);
  press(desk, READY_AT, IDLE);
  assert(desk.remote_ready(READY_AT));
  return desk;
}

void blocks_physical_keys_without_ha_and_waits_for_release() {
  auto desk = ready(true);
  assert(desk.keyboard_locked());
  desk.context(1401, false, DeskCoordinator::Power::On);
  for (uint8_t key : {M, MEMORY, uint8_t{4}, uint8_t{8}, UP, DOWN}) {
    press(desk, 1402, IDLE);
    press(desk, 1403, key);
    assert(desk.key() == IDLE);
  }
  assert(!desk.start_target(1404, 80));
  desk.set_keyboard_locked(1405, false);
  assert(!desk.keyboard_locked());
  press(desk, 1406, DOWN);
  assert(desk.key() == IDLE);

  auto corrupt = keyboard_frame(IDLE);
  ++corrupt.back();
  desk.keyboard(1407, corrupt);
  press(desk, 1408, DOWN);
  assert(desk.key() == IDLE);

  press(desk, 1409, IDLE);
  press(desk, 1410, DOWN);
  assert(desk.key() == DOWN);
}

void keeps_remote_target_with_physical_key_held() {
  auto desk = ready();
  press(desk, 1401, UP);
  assert(desk.key() == UP);
  desk.set_keyboard_locked(1402, true);
  assert(desk.key() == IDLE);

  feedback(desk, 1410, 1760);
  press(desk, 1760, UP);
  assert(desk.start_target(1761, 70));
  assert(desk.key() == DOWN);
  press(desk, 1762, UP);
  assert(desk.target_active() && desk.key() == DOWN);

  desk.set_keyboard_locked(1763, false);
  press(desk, 1764, UP);
  assert(desk.target_active() && desk.key() == DOWN);
  press(desk, 1765, IDLE);
  press(desk, 1766, UP);
  assert(!desk.target_active() && desk.key() == IDLE);
  press(desk, 1767, UP);
  assert(desk.key() == IDLE);
  press(desk, 1768, IDLE);
  press(desk, 1769, UP);
  assert(desk.key() == UP);
}

void toggling_lock_preserves_remotely_started_actions() {
  auto desk = ready();
  assert(desk.start_target(1401, 85));
  desk.set_keyboard_locked(1402, true);
  assert(desk.target_active() && desk.key() == UP);
  desk.stop(1403);
  assert(!desk.target_active() && desk.key() == IDLE);

  desk = ready();
  assert(desk.recall_memory(1401, MEMORY));
  desk.set_keyboard_locked(1402, true);
  press(desk, 1403, DOWN);
  assert(desk.native_active() && desk.key() == MEMORY);
  feedback(desk, 1410, 1510);
  assert(desk.native_active() && desk.key() == IDLE);
  desk.set_keyboard_locked(1511, false);
  press(desk, 1512, DOWN);
  assert(desk.native_active() && desk.key() == IDLE);
  desk.context(1513, false, DeskCoordinator::Power::On);
  assert(desk.key() == UP);
}

void locking_cancels_local_recall_with_one_pulse() {
  auto desk = ready();
  press(desk, 1401, MEMORY);
  assert(desk.native_active() && desk.key() == MEMORY);
  press(desk, 1402, IDLE);
  assert(desk.native_active() && desk.key() == IDLE);
  desk.set_keyboard_locked(1403, true);
  assert(desk.key() == UP);
  press(desk, 1404, DOWN);
  assert(desk.key() == UP);
  desk.tick(1502);
  assert(desk.key() == UP);
  desk.tick(1503);
  assert(desk.key() == IDLE);
  assert(!desk.recall_memory(1504, MEMORY));
  feedback(desk, 1510, 2020);
  assert(desk.recall_memory(2021, MEMORY));
  assert(desk.key() == MEMORY);
}

void remote_wake_is_available_with_locked_keyboard() {
  auto desk = ready(true);
  auto blank = standby();
  feedback(desk, 1410, 1950, blank);
  press(desk, 1950, UP);
  assert(desk.wake_display(1951) && desk.key() == M);
  feedback(desk, 1960, 2160, blank);
  assert(desk.key() == IDLE && !desk.target_active());
  feedback(desk, 2170, 2510, blank);
  assert(desk.wake_display(2511) && desk.key() == M);
  feedback(desk, 2520, 3030);
  assert(desk.key() == IDLE && !desk.target_active());
  assert(desk.start_target(3031, 80) && desk.key() == UP);
  desk.tick(3332);
  assert(!desk.target_active() && desk.key() == IDLE);
  assert(desk.keyboard_locked());
}

void remote_commands_wait_for_a_stable_height_after_wake() {
  for (bool recall : {false, true}) {
    auto desk = ready(true);
    feedback(desk, 1410, 1950, standby());
    press(desk, 1950, UP);
    assert(!desk.start_target(1951, 150));
    assert(!desk.recall_memory(1951, 0x10));
    assert(recall ? desk.recall_memory(1951, MEMORY) : desk.start_target(1951, 70));
    assert(desk.key() == M && !desk.target_active() && !desk.native_active());
    assert(!desk.recall_memory(1952, 4));
    feedback(desk, 1960, 2450);
    assert(desk.key() == IDLE && !desk.target_active() && !desk.native_active());
    feedback(desk, 2460, 2460);
    assert(desk.key() == (recall ? MEMORY : DOWN));
    assert(desk.keyboard_locked());
  }
}

void cancelled_wake_never_starts_a_delayed_command() {
  enum class Cancel { Stop, Disconnect, LocalKey, NoFeedback, NativeLock, Timeout };
  for (auto cancel : {Cancel::Stop, Cancel::Disconnect, Cancel::LocalKey,
                      Cancel::NoFeedback, Cancel::NativeLock, Cancel::Timeout}) {
    auto desk = ready(false);
    feedback(desk, 1410, 1950, standby());
    assert(desk.recall_memory(1951, MEMORY));
    assert(desk.key() == M);
    if (cancel == Cancel::Stop) desk.stop(1970);
    if (cancel == Cancel::Disconnect) desk.context(1970, false, DeskCoordinator::Power::On);
    if (cancel == Cancel::LocalKey) press(desk, 1970, UP);
    if (cancel == Cancel::NoFeedback) desk.tick(2252);
    if (cancel == Cancel::NativeLock) {
      Display native_lock;
      native_lock.locked = true;
      desk.controller(1970, native_lock);
    }
    if (cancel == Cancel::Timeout) feedback(desk, 1960, 3960, standby());
    assert(desk.key() == IDLE);
    press(desk, 3970, IDLE);
    desk.context(3970, true, DeskCoordinator::Power::On);
    feedback(desk, 3970, 6000);
    assert(desk.key() == IDLE && !desk.native_active());
    assert(desk.recall_memory(6001, MEMORY) && desk.key() == MEMORY);
  }
}
}

int main() {
  blocks_physical_keys_without_ha_and_waits_for_release();
  keeps_remote_target_with_physical_key_held();
  toggling_lock_preserves_remotely_started_actions();
  locking_cancels_local_recall_with_one_pulse();
  remote_wake_is_available_with_locked_keyboard();
  remote_commands_wait_for_a_stable_height_after_wake();
  cancelled_wake_never_starts_a_delayed_command();
  std::cout << "Cenarios da trava virtual passaram\n";
}
