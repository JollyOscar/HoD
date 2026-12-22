// Sorin Valcrest's move rules: timing, damage multipliers, MP costs, reach and the focus meter.
// Pure logic, no engine, so tools/tests/sorin_moves_core_test.cpp can check it offline.
// All balance numbers live in kTune.
//
// Distances are world units (a standing character is about 80 tall), times are seconds, powers
// multiply the ATK the game computes for the equipped weapon (STR, gear and mastery included).

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace harmony::sorin {

struct Tuning {
  // Quickdraw: hold attack to sheathe, release to draw.
  float draw_charge = 0.55f;    // hold time until a draw is ready
  float draw_window = 0.16f;    // release this soon after "ready" = perfect draw
  float draw_recover = 0.35f;   // after a draw the blade is on its way back: charging starts this much later
  float draw_power = 1.4f;
  float draw_perfect_power = 1.8f;
  float draw_reach = 170.0f;
  float draw_perfect_reach = 230.0f;
  float draw_height = 90.0f;
  float draw_active = 0.10f;

  // Distant cut: a slash that opens on an enemy across the room.
  float far_mp = 14.0f;
  float far_power = 1.3f;
  float far_range = 760.0f;     // furthest target
  float far_near = 60.0f;       // closer than this it is no distant cut: aim past it
  float far_rise = 280.0f;      // furthest target above / below
  float far_default = 380.0f;   // no target: opens this far ahead
  float far_delay = 0.22f;
  float far_width = 170.0f, far_height = 130.0f;
  float far_active = 0.10f;
  float far_cooldown = 0.55f;

  // Dash cut: slide through enemies; the cut lands after he stops.
  float dash_mp = 10.0f;
  float dash_power = 1.35f;
  float dash_speed = 1700.0f;
  float dash_time = 0.17f;      // no damage taken while dashing
  float dash_delay = 0.23f;     // the click of the sheath in his dash_end animation
  float dash_height = 80.0f;
  float dash_active = 0.10f;
  float dash_cooldown = 0.65f;

  // Orbiting blades: four blades circle him, then fly at a target.
  float blade_mp = 22.0f;
  float blade_power = 0.20f;       // per touch while circling
  float blade_shot_power = 0.35f;  // per blade fired
  float blade_time = 4.0f;
  float blade_radius = 85.0f;
  float blade_spin = 5.5f;         // radians per second
  float blade_size = 44.0f;
  float blade_rehit = 0.5f;
  float blade_shot_speed = 1100.0f;
  float blade_shot_time = 0.7f;
  float blade_shot_gap = 0.07f;    // between two blades leaving

  // Focus: perfect draws fill it, hits taken empty one pip; it powers the awakened form.
  int focus_max = 5;
  int focus_awaken = 3;
  float focus_power = 0.03f;       // skill power per pip
  float focus_hold = 12.0f;        // a pip fades after this long without a perfect draw

  // Awakened form.
  float awake_mp_per_s = 9.0f;
  float awake_power = 1.15f;
  float awake_charge = 0.70f;      // draw charge time multiplier
};
inline constexpr Tuning kTune{};
inline constexpr int kBlades = 4;

// Per-sword traits (1 = the numbers above).
struct SwordTraits {
  float power = 1.0f;
  float charge = 1.0f;
  float reach = 1.0f;
  float perfect_mp = 4.0f;  // MP given back by a perfect draw
};

struct Rect {
  float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
};

// `dir` is +1 (right) or -1 (left); the box starts at x and reaches `reach` ahead.
inline Rect AheadRect(float x, float cy, int dir, float reach, float height) {
  const float tip = x + static_cast<float>(dir) * reach;
  return {std::min(x, tip), cy - height * 0.5f, std::max(x, tip), cy + height * 0.5f};
}
inline Rect CentredRect(float cx, float cy, float w, float h) {
  return {cx - w * 0.5f, cy - h * 0.5f, cx + w * 0.5f, cy + h * 0.5f};
}

enum class DrawResult : uint8_t { kNone, kReady, kNormal, kPerfect };

// The held attack button: a tap does nothing here (the game swings as usual).
struct DrawCharge {
  bool charging = false;
  bool ready = false;
  float held = 0.0f;  // below 0 while the last draw is still recovering
  float wait = 0.0f;

  static float ChargeTime(const SwordTraits& t, bool awake) {
    return kTune.draw_charge * std::clamp(t.charge, 0.4f, 2.0f) * (awake ? kTune.awake_charge : 1.0f);
  }
  void Cancel() {
    charging = ready = false;
    held = 0.0f;
  }

  // kReady is returned once, on the frame the charge completes.
  DrawResult Step(bool pressed, bool held_now, float dt, const SwordTraits& t, bool awake) {
    wait = std::max(0.0f, wait - dt);
    if (pressed) {
      charging = true;
      ready = false;
      held = -wait;
      return DrawResult::kNone;
    }
    if (!charging) return DrawResult::kNone;
    const float need = ChargeTime(t, awake);
    if (held_now) {
      held += dt;
      if (!ready && held >= need) {
        ready = true;
        return DrawResult::kReady;
      }
      return DrawResult::kNone;
    }
    const float over = held - need;
    const bool was_ready = ready;
    Cancel();
    if (!was_ready) return DrawResult::kNone;
    wait = kTune.draw_recover;
    return over <= kTune.draw_window ? DrawResult::kPerfect : DrawResult::kNormal;
  }
};

struct Focus {
  int pips = 0;
  float idle = 0.0f;
  bool awake = false;

  void OnPerfect() {
    pips = std::min(pips + 1, kTune.focus_max);
    idle = 0.0f;
  }
  void OnHurt() {
    if (!awake) pips = std::max(pips - 1, 0);
  }
  bool CanAwaken() const { return !awake && pips >= kTune.focus_awaken; }
  bool Awaken() {
    if (!CanAwaken()) return false;
    pips -= kTune.focus_awaken;
    awake = true;
    return true;
  }
  void Step(float dt) {
    if (pips == 0 || awake) {
      idle = 0.0f;
      return;
    }
    idle += dt;
    if (idle >= kTune.focus_hold) {
      --pips;
      idle = 0.0f;
    }
  }
  float Power() const {
    return (1.0f + kTune.focus_power * static_cast<float>(pips)) * (awake ? kTune.awake_power : 1.0f);
  }
};

// Damage handed to the game's hit code (its DEF and resistances still apply). Never below 1.
inline int MoveDamage(float weapon_atk, float move_power, const SwordTraits& t, const Focus& f) {
  if (!std::isfinite(weapon_atk) || weapon_atk <= 0.0f) weapon_atk = 1.0f;
  const float d = weapon_atk * move_power * t.power * f.Power();
  return static_cast<int>(std::clamp(d + 0.5f, 1.0f, 9999.0f));
}

// Is an enemy at offset (dx, dy) a valid distant-cut target, and how good (smaller = better)?
// Negative = not a target.
inline float TargetScore(float dx, float dy, int dir) {
  if (!std::isfinite(dx) || !std::isfinite(dy)) return -1.0f;
  const float ahead = dx * static_cast<float>(dir);
  if (ahead < kTune.far_near || ahead > kTune.far_range || std::fabs(dy) > kTune.far_rise) return -1.0f;
  return ahead + std::fabs(dy) * 1.5f;
}

inline void BladePos(float cx, float cy, float age, int i, float* x, float* y) {
  const float a = age * kTune.blade_spin + 6.2831853f * static_cast<float>(i) / kBlades;
  *x = cx + std::cos(a) * kTune.blade_radius;
  *y = cy + std::sin(a) * kTune.blade_radius * 0.6f;
}

// His own sprite animations (p_sorin.opd, tools/build_sorin_art.py); 0..103 are the base game's.
struct Anim {
  int id = 0;
  int ticks = 0;      // whole length, 60 per second
  bool loop = false;
  int next = 0;       // plays after it while he stands still (0 = none)
};
inline constexpr int kAnimCount = 130;
inline constexpr Anim kAnims[] = {
    {104, 5, false, 105}, {105, 24, true, 0},   {107, 16, false, 0},  {109, 21, false, 110},
    {110, 33, false, 0},  {111, 10, true, 0},   {112, 13, false, 0},  {113, 12, true, 0},
    {114, 14, false, 0},  {116, 4, true, 0},    {117, 31, false, 0},  {118, 34, false, 0},
    {119, 23, false, 0},  {120, 18, false, 0},  {121, 34, false, 0},  {122, 36, true, 0},
    {123, 19, false, 0},
};
inline constexpr const Anim* FindAnim(int id) {
  for (const Anim& a : kAnims) {
    if (a.id == id) return &a;
  }
  return nullptr;
}

// The pose being shown instead of the game's animation; 0 = the game's own.
struct Pose {
  int id = 0;
  float t = 0;  // ticks

  void Play(int anim) {
    if (id == anim) {
      if (const Anim* a = FindAnim(anim); a && a->loop) return;  // keep looping
    }
    id = FindAnim(anim) ? anim : 0;
    t = 0;
  }
  void Stop() { *this = {}; }
  void Step(float dt, bool standing) {
    const Anim* a = FindAnim(id);
    if (!a) return;
    t += dt * 60.0f;
    if (t < static_cast<float>(a->ticks)) return;
    if (a->loop) {
      t = std::fmod(t, static_cast<float>(a->ticks));
    } else if (a->next && standing) {
      id = a->next;
      t = 0;
    } else {
      Stop();
    }
  }
};

// World to window: the camera shows view_w x view_h units / zoom from (cam_x, cam_y), and the
// picture sits letterboxed in the middle of the window.
struct View {
  float cam_x = 0, cam_y = 0, zoom = 1, view_w = 1920, view_h = 1080;
  float win_w = 1920, win_h = 1080;
  bool Valid() const {
    return std::isfinite(cam_x) && std::isfinite(cam_y) && zoom > 0.01f && zoom < 100.0f &&
           view_w > 0 && view_h > 0 && win_w > 0 && win_h > 0;
  }
  float Fit() const { return std::min(win_w / view_w, win_h / view_h); }
  float Scale() const { return zoom * Fit(); }  // window pixels per world unit
  float X(float wx) const { return (win_w - view_w * Fit()) * 0.5f + (wx - cam_x) * Scale(); }
  float Y(float wy) const { return (win_h - view_h * Fit()) * 0.5f + (wy - cam_y) * Scale(); }
};

}  // namespace harmony::sorin
