// Sorin Valcrest's move rules: timing, damage multipliers, MP costs, reach and the focus meter.
// Pure logic, no engine, so tools/tests/sorin_moves_core_test.cpp can check it offline.
// All balance numbers live in kTune.
//
// Distances are world units = sprite pixels (Sorin stands about 50 tall), times are seconds, powers
// multiply the ATK the game computes for the equipped weapon (STR, gear and mastery included).
//
// What is drawn is what hits: a draw hits with the attack boxes of his sprite frames, then with its
// flying edge (Wave); every other box below has the size its effect is drawn with.

#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace harmony::sorin {

struct Tuning {
  // Quickdraw: hold attack to sheathe, release to draw.
  float draw_charge = 0.55f;    // hold time until a draw is ready
  float draw_window = 0.193f;   // release this soon after "ready" = perfect draw
  float draw_recover = 0.35f;   // after a draw the blade is on its way back: charging starts this much later
  float draw_power = 1.1f;
  float draw_perfect_power = 2.2f;  // twice a late one: the timing is what makes him strong
  // Chosen by the attack boxes of the game's own weapons: past its swords and spears, about as far as the longest whip.
  float draw_reach = 110.0f;
  float draw_perfect_reach = 145.0f;
  // The flying edge carries on where the slash in his sprite ends.
  float wave_delay = 0.05f;
  float wave_from = 50.0f, wave_perfect_from = 70.0f;
  float wave_time = 0.10f;
  float wave_width = 34.0f;
  float wave_half = 32.0f, wave_perfect_half = 44.0f;  // half its height

  // Distant cut: a slash that opens on an enemy across the room.
  float far_mp = 10.5f;
  float far_power = 1.0f;
  float far_range = 260.0f;     // furthest target
  float far_near = -90.0f;      // nearest: the middle of a big enemy he stands in may already be behind him
  float far_open = 20.0f;       // but the cut never opens closer than this ahead of him
  float far_rise = 150.0f;      // furthest target above / below
  float far_default = 170.0f;   // no target: opens this far ahead
  float aim_rise = 24.0f;       // an enemy stands on its position: aim at its middle
  float far_delay = 0.22f;
  float far_width = 150.0f, far_height = 100.0f;
  float far_cooldown = 0.55f;
  // Held: a bigger one. The same damage for its MP and for each of its hits as the quick one, and about the same
  // per second; what the wait buys is the bigger space it cuts.
  float far_charge = 0.8f;      // hold time
  float far_big_mp = 18.0f;
  float far_big_power = 1.7f;
  float far_big_width = 210.0f, far_big_height = 140.0f;
  float far_big_cooldown = 0.9f;
  float far_lead = 0.07f;       // a quick one leaves when the button is let go: up to this much of the press is made good

  // Dash cut: slide through enemies; the cut lands after he stops.
  float dash_mp = 7.0f;
  float dash_power = 1.35f;
  float dash_speed = 1120.0f;   // 190 px in all
  float dash_time = 0.17f;      // no damage taken while dashing
  float dash_delay = 0.23f;     // the click of the sheath in his dash_end animation
  float dash_height = 52.0f;
  float dash_past = 12.0f;      // the cut reaches this far past both ends of the dash
  float dash_cooldown = 0.65f;

  // Orbiting blades: four blades circle him, then fly at a target.
  float blade_mp = 16.0f;
  float blade_power = 0.15f;       // per touch while circling
  float blade_shot_power = 0.30f;  // per blade fired
  float blade_time = 4.0f;
  float blade_radius = 85.0f;
  float blade_spin = 5.5f;         // radians per second
  float blade_size = 42.0f;
  float blade_rehit = 0.5f;
  float blade_shot_speed = 1100.0f;
  float blade_shot_time = 0.7f;
  float blade_shot_gap = 0.07f;    // between two blades leaving
  float blade_near = 60.0f, blade_range = 760.0f, blade_rise = 280.0f;  // the enemies they fly at
  float blade_default = 380.0f;    // no target: where they cross

  float input_buffer = 0.15f;   // a skill button pressed this much too early still counts
  float skill_buffer = 0.35f;   // the same for B and the blades: longer than any of his moves he can't act in, so none is lost
  float dive_early = 0.08f;     // letting go this soon before a dive kick lands is as good as on the hit

  // Focus: perfect draws fill it, hits taken empty one pip; it powers the awakened form.
  int focus_max = 5;
  int focus_awaken = 5;     // all of them
  float focus_power = 0.02f;       // skill power per pip
  float focus_perfect = 0.02f;     // on top of that, perfect draws only: the reward for keeping the meter full
  float focus_hold = 12.0f;        // a pip fades after this long without a perfect draw

  // Awakened form.
  float awake_mp_per_s = 6.0f;
  float awake_power = 1.20f;       // about what the five pips it costs gave a perfect draw (1.10 x 1.10)
  float awake_perfect_mp = 0.5f;   // a perfect draw gives this much of the sword's MP back while awakened
  float awake_charge = 0.85f;      // draw charge time multiplier
};
inline constexpr Tuning kTune{};
inline constexpr int kBlades = 4;

// Skills that cut several times: when each cut lands (after the move's own delay) and its share of
// the move's power. The shares add up to a little over 1 because every hit pays the enemy's DEF again.
struct Beat {
  float at = 0;
  float share = 1;
};
inline constexpr Beat kFarBeats[] = {{0.0f, 0.20f}, {0.06f, 0.20f}, {0.12f, 0.20f}, {0.20f, 0.50f}};
inline constexpr Beat kFarBigBeats[] = {{0.0f, 0.12f},  {0.06f, 0.12f}, {0.12f, 0.12f}, {0.18f, 0.12f},
                                        {0.24f, 0.12f}, {0.30f, 0.12f}, {0.40f, 0.38f}};
inline bool IsBigFar(float width) { return width > (kTune.far_width + kTune.far_big_width) * 0.5f; }
inline constexpr Beat kDashBeats[] = {{0.0f, 0.28f}, {0.07f, 0.28f}, {0.16f, 0.52f}};
// A perfect draw: the draw itself, then two echoes along the whole way of its edge, far enough apart to
// feel each one; the last is the heavy one. Its sound has the same beats (tools/gen_sorin_perfect.py).
inline constexpr Beat kPerfectBeats[] = {{0.0f, 0.50f}, {0.15f, 0.20f}, {0.30f, 0.36f}};
// The answer of his counter: two slashes and no flying edge. Together they are worth what the three cuts of a perfect
// draw are, in the same box, and the last lands at the same moment.
inline constexpr Beat kCounterBeats[] = {{0.10f, 0.53f}, {0.30f, 0.53f}};
inline constexpr float kStrongShare = 0.35f;  // a cut with this much of the power throws the big sparks
inline constexpr float kBeatActive = 0.05f;
inline constexpr float kEchoFrom = 18.0f;    // an echo starts this far ahead of him
template <size_t N>
constexpr float LastBeat(const Beat (&b)[N]) { return b[N - 1].at; }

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

// The flying edge of a draw: a crescent that runs from the sword to the full reach. Drawing and
// damage both ask here. `prev` = its age one step earlier, so a slow frame leaves no gap.
struct Wave {
  bool live = false;
  float front = 0, back = 0;  // distance ahead of him
  float t = 0;                // 0..1 along its way
};
inline Wave WaveAt(float age, float prev, float reach, bool perfect) {
  if (age < kTune.wave_delay || prev >= kTune.wave_delay + kTune.wave_time) return {};
  const float from = std::min(perfect ? kTune.wave_perfect_from : kTune.wave_from, reach);
  const auto way = [](float a) { return std::clamp((a - kTune.wave_delay) / kTune.wave_time, 0.0f, 1.0f); };
  const auto at = [&](float a) { return from + (reach - from) * way(a); };
  return {true, at(age), at(prev) - kTune.wave_width, way(age)};
}
// Its middle: the lower end runs along the ground he stands on.
inline float WaveMid(float cy, bool perfect) {
  return cy + 26.0f - (perfect ? kTune.wave_perfect_half : kTune.wave_half);
}
inline Rect WaveRect(const Wave& w, float x, float cy, int dir, bool perfect) {
  const float a = x + static_cast<float>(dir) * w.back, b = x + static_cast<float>(dir) * w.front;
  const float h = perfect ? kTune.wave_perfect_half : kTune.wave_half;
  return {std::min(a, b), cy - h, std::max(a, b), cy + h};
}

// The echoes of a perfect draw: from just ahead of him to the draw's full reach.
inline Rect EchoRect(float x, float mid, int dir, float reach) {
  const float a = x + static_cast<float>(dir) * kEchoFrom, b = x + static_cast<float>(dir) * reach;
  return {std::min(a, b), mid - kTune.wave_perfect_half, std::max(a, b), mid + kTune.wave_perfect_half};
}

// The two slashes of his counter: as far and as high as the echoes, and from right in front of him, because what he
// catches usually touches him.
inline Rect CounterRect(float x, float mid, int dir, float reach) {
  Rect r = EchoRect(x, mid, dir, reach);
  (dir > 0 ? r.x0 : r.x1) = x + static_cast<float>(dir) * 2.0f;
  return r;
}

// Which way he answers: to what hit him (`dx` from him), so he turns if that is behind him. A big enemy he stands in has its
// middle anywhere, so a little behind does not count.
inline int CounterSide(float dx, int dir) { return dx * static_cast<float>(dir) < -30.0f ? -dir : dir; }
inline constexpr float kCounterFall = 60.0f;  // he falls no faster than this while he answers in the air

// A box of a sprite frame (pixels from his feet, x forward) in the room.
inline Rect SpriteRect(float feet_x, float feet_y, int dir, int x, int y, int w, int h) {
  const float a = feet_x + static_cast<float>(dir * x), b = feet_x + static_cast<float>(dir * (x + w));
  return {std::min(a, b), feet_y + static_cast<float>(y), std::max(a, b), feet_y + static_cast<float>(y + h)};
}

// The colours of each sword (close to its picture, tools/build_sorin_swords.py) and what flies off
// it when it cuts.
enum class Spark : uint8_t { kSteel, kAsh, kPetal, kFrost, kEmber, kLeaf, kBolt, kStar, kHoly };
struct Rgb {
  uint8_t r = 0, g = 0, b = 0;
};
struct SwordLook {
  Rgb edge, mid, core;
  Spark spark = Spark::kSteel;
  float size = 1.0f;  // richer effects on the better swords
};
inline constexpr int kSwords = 17;
static_assert(kSwords <= 64);  // PackLook sends 6 bits

// One byte of a packet: the sword's look (low 4 bits + the top 2) and a 2-bit value of the effect.
inline constexpr uint8_t PackLook(int look, int extra) {
  return static_cast<uint8_t>((look & 15) | ((extra & 3) << 4) | (((look >> 4) & 3) << 6));
}
inline constexpr int PackedLook(uint8_t b) { return (b & 15) | ((b >> 6) << 4); }
inline constexpr int PackedExtra(uint8_t b) { return (b >> 4) & 3; }

inline constexpr SwordLook kLooks[kSwords] = {
    {{112, 80, 58}, {178, 146, 116}, {236, 224, 206}, Spark::kSteel, 0.9f},     // Threadbare Edge
    {{112, 126, 140}, {188, 202, 214}, {240, 246, 250}, Spark::kAsh, 1.0f},     // Ashen Reed
    {{116, 40, 176}, {190, 104, 240}, {246, 222, 255}, Spark::kPetal, 1.0f},    // Widow's Hour
    {{36, 132, 206}, {124, 210, 248}, {232, 250, 255}, Spark::kFrost, 1.0f},    // Cold Courtesy
    {{170, 14, 44}, {238, 52, 74}, {255, 206, 206}, Spark::kEmber, 1.05f},      // Last Argument
    {{18, 124, 72}, {70, 206, 128}, {226, 255, 226}, Spark::kLeaf, 1.1f},       // Valcrest Unbowed
    {{26, 66, 232}, {78, 142, 255}, {222, 236, 255}, Spark::kFrost, 1.15f},     // Cold Courtesy +1
    {{216, 52, 8}, {255, 140, 30}, {255, 240, 196}, Spark::kEmber, 1.2f},       // Last Argument +1
    {{24, 164, 92}, {232, 226, 96}, {255, 255, 228}, Spark::kLeaf, 1.2f},       // Valcrest Unbowed +1
    {{240, 146, 16}, {255, 214, 64}, {255, 252, 226}, Spark::kLeaf, 1.3f},      // Valcrest Unbowed +2
    {{0, 124, 130}, {52, 220, 208}, {222, 255, 250}, Spark::kFrost, 1.1f},      // Murasame
    {{190, 162, 96}, {255, 240, 194}, {255, 255, 250}, Spark::kHoly, 1.1f},     // Onimaru
    {{112, 48, 22}, {196, 112, 66}, {250, 222, 196}, Spark::kEmber, 1.15f},     // Dojigiri
    {{112, 140, 0}, {214, 255, 40}, {250, 255, 206}, Spark::kBolt, 1.15f},      // Kusanagi
    {{34, 18, 132}, {92, 72, 232}, {222, 214, 255}, Spark::kStar, 1.3f},        // Starless Meridian
    {{44, 50, 60}, {104, 114, 130}, {214, 222, 232}, Spark::kSteel, 1.2f},      // unsharpened iron: the blunt ones
    {{120, 190, 255}, {226, 244, 255}, {255, 255, 255}, Spark::kFrost, 1.35f},  // Yamato: white, light blue edge
};
inline constexpr const SwordLook& LookOf(int sword) {
  return kLooks[sword >= 0 && sword < kSwords ? sword : 0];
}

// The mouth of his sheath in each stance, from his middle (20.5 above his feet) and facing right, y down:
// where a perfect draw shines.
struct Spot {
  float x = 0, y = 0;
};
inline constexpr Spot kSheathStand{-4, -3.5f}, kSheathCrouch{-3, 5.5f}, kSheathAir{-3, -5.5f};
inline constexpr Spot SheathOf(int pose) {
  switch (pose) {
    case 109: return {-8, -2.5f};  // the perfect draws: standing, in the air, crouching
    case 136: return {-10, -1.0f};
    case 137: return {-11, 0.0f};
    case 112: return kSheathAir;  // charging in the air, crouching, else standing
    case 114: return kSheathCrouch;
    default: return kSheathStand;
  }
}

// One particle of a burst, `age` seconds after it started (y down). Same seed = same path.
struct Mote {
  float x = 0, y = 0, turn = 0, size = 0, life = 0;  // life: 1 = new, 0 = gone
};
inline float Rand01(uint32_t n) {
  n = (n ^ 61u) ^ (n >> 16);
  n *= 9u;
  n ^= n >> 4;
  n *= 0x27d4eb2du;
  n ^= n >> 15;
  return static_cast<float>(n & 0xFFFFu) / 65535.0f;
}
inline Mote MoteAt(Spark kind, uint32_t seed, float age, float aim, float spread, float speed) {
  float span = 0.28f, fall = 420.0f, sway = 0.0f;
  switch (kind) {
    case Spark::kSteel: break;
    case Spark::kAsh: span = 0.55f; fall = -30.0f; sway = 6.0f; break;
    case Spark::kPetal: span = 0.65f; fall = 60.0f; sway = 9.0f; break;
    case Spark::kFrost: span = 0.45f; fall = 150.0f; break;
    case Spark::kEmber: span = 0.5f; fall = -170.0f; sway = 3.0f; break;
    case Spark::kLeaf: span = 0.6f; fall = 40.0f; sway = 7.0f; break;
    case Spark::kBolt: span = 0.22f; fall = 0.0f; break;
    case Spark::kStar: span = 0.7f; fall = -12.0f; break;
    case Spark::kHoly: span = 0.6f; fall = -70.0f; break;
  }
  span *= 0.7f + 0.3f * Rand01(seed + 503u);
  Mote m;
  if (age < 0.0f || age >= span) return m;
  const float a = aim + (Rand01(seed) - 0.5f) * spread;
  const float v = speed * (0.35f + 0.65f * Rand01(seed + 101u));
  const float phase = Rand01(seed + 307u) * 6.2831853f;
  const float go = v * (1.0f - std::exp(-5.0f * age)) / 5.0f;  // air drag
  m.x = std::cos(a) * go + sway * (std::sin(phase + age * 9.0f) - std::sin(phase));
  m.y = std::sin(a) * go + 0.5f * fall * age * age;
  m.turn = phase + age * 7.0f;
  m.size = 0.6f + 0.6f * Rand01(seed + 709u);
  m.life = 1.0f - age / span;
  return m;
}

// The awakened aura: a flame that hangs on a column of springs from his feet to above his head.
// The feet follow him at once; the higher a joint, the softer its spring, so the tip leans back when he runs and swings
// past him when he stops. It never leaves his body: up to his head no joint is more than about 12 px behind. Drawing only.
struct Aura {
  static constexpr int kJoints = 7;
  static constexpr float kFeet = 27.0f, kTop = -52.0f;  // from his middle (y down)
  static constexpr float kFeetLag = 3.0f, kMaxLag = 26.0f;
  struct Joint {
    float x = 0, y = 0, vx = 0, vy = 0;
  };
  Joint j[kJoints];
  float body_x = 0, body_y = 0;
  float level = 0;  // 0 = gone, 1 = burning
  float time = 0;

  static float RestY(int i) { return kFeet + (kTop - kFeet) * static_cast<float>(i) / (kJoints - 1); }

  void Step(float x, float y, bool on, float dt) {
    if (!(dt > 0.0f)) return;
    dt = std::min(dt, 0.1f);
    if (level <= 0.0f || std::fabs(x - body_x) > 260.0f || std::fabs(y - body_y) > 260.0f) {  // new, or he warped
      for (int i = 0; i < kJoints; ++i) j[i] = {x, y + RestY(i), 0, 0};
      body_x = x;
      body_y = y;
    }
    time += dt;
    level = std::clamp(level + (on ? dt / 0.35f : -dt / 0.45f), 0.0f, 1.0f);
    const int n = std::max(1, static_cast<int>(std::ceil(dt * 240.0f)));
    const float h = dt / static_cast<float>(n), x0 = body_x, y0 = body_y;
    const float wind_x = 0.04f * (x - x0) / dt, wind_y = 0.03f * (y - y0) / dt;  // leans back the faster he goes
    for (int s = 1; s <= n; ++s) {
      const float k = static_cast<float>(s) / static_cast<float>(n);
      const float bx = x0 + (x - x0) * k, by = y0 + (y - y0) * k;
      for (int i = 0; i < kJoints; ++i) {
        const float up = static_cast<float>(i) / (kJoints - 1);
        const float w = 80.0f - 64.0f * std::sqrt(up), damp = 2.0f * (0.75f - 0.45f * up) * w;  // rad/s, springier on top
        const float tx = bx, ty = by + RestY(i), bend = up * std::sqrt(up);
        j[i].vx += ((tx - wind_x * bend - j[i].x) * w * w - j[i].vx * damp) * h;
        j[i].vy += ((ty - wind_y * bend - j[i].y) * w * w - j[i].vy * damp) * h;
        j[i].x += j[i].vx * h;
        j[i].y += j[i].vy * h;
        const float lag = kFeetLag + (kMaxLag - kFeetLag) * up * up;
        j[i].x = std::clamp(j[i].x, tx - lag, tx + lag);
        j[i].y = std::clamp(j[i].y, ty - lag * 0.5f, ty + lag * 0.5f);
      }
    }
    body_x = x;
    body_y = y;
  }

  // The middle of the flame at height t (0 = feet, 1 = tip), smooth between the joints.
  void At(float t, float* x, float* y) const {
    const float f = std::clamp(t, 0.0f, 1.0f) * (kJoints - 1);
    const int i = std::min(static_cast<int>(f), kJoints - 2);
    const float u = f - static_cast<float>(i);
    const auto mix = [&](float Joint::*m) {
      const float a = j[std::max(i - 1, 0)].*m, b = j[i].*m, c = j[i + 1].*m, d = j[std::min(i + 2, kJoints - 1)].*m;
      return b + 0.5f * u * (c - a + u * (2 * a - 5 * b + 4 * c - d + u * (3 * (b - c) + d - a)));
    };
    *x = mix(&Joint::x) + 6.0f * t * t * std::sin(t * 7.0f - time * 9.0f);  // the tip licks about
    *y = mix(&Joint::y);
  }

  // Half its width at height t: round his body, narrow above the head, the edge flickers upwards.
  float Half(float t, int side) const {
    const float body = 24.0f * std::pow(std::max(0.0f, 1.0f - t), 0.85f) * (0.80f + 0.60f * std::sin(std::pow(t, 0.7f) * 3.14159f));
    const float p = side < 0 ? 0.0f : 2.1f;
    const float flick = std::sin(t * 13.0f - time * 11.0f + p) * 3.6f + std::sin(t * 23.0f - time * 17.0f + p * 1.7f) * 2.2f;
    return std::max(0.0f, body + flick * std::min(1.0f, 3.0f * (1.0f - t)) * (0.35f + t));
  }
};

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
  // The moment comes again: letting go within draw_window from now is a perfect draw.
  void Rearm(const SwordTraits& t, bool awake) { held = ChargeTime(t, awake); }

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

// The held distant cut button: a tap gives the quick one as it is let go, a full charge the big one.
enum class FarResult : uint8_t { kNone, kReady, kQuick, kBig };
struct FarCharge {
  bool charging = false, ready = false;
  float held = 0.0f;
  void Cancel() { *this = {}; }
  FarResult Step(bool pressed, bool held_now, float dt) {
    if (pressed) {
      charging = true;
      ready = false;
      held = 0.0f;
    }
    if (!charging) return FarResult::kNone;
    if (!held_now) {
      const bool big = ready;
      charging = ready = false;
      return big ? FarResult::kBig : FarResult::kQuick;
    }
    held += dt;
    if (ready || held < kTune.far_charge) return FarResult::kNone;
    ready = true;
    return FarResult::kReady;
  }
};

// Attack with the stick held to a side: the game's swing would stop him, so it does not see the button and he
// walks on while he charges. Let go before a draw is ready, it was a tap after all: then the swing comes.
// The same in the middle of one of his moves (KeepsMove): the game's swing would break it off. A tap then swings when
// the button is let go, at the earliest when he can act again (`waits`).
// `motion` = with this press the game's own list of recent inputs is one of its motions (quarter circle +
// attack): the game gets the button.
// Pressed standing still, the swing comes at once as ever. If he then holds on and pushes the stick, Cuts() ends
// that swing. Nothing is won by it: once it may have hit,
// he can't begin another before it would have been over.
struct RunHold {
  static constexpr float kCutAfter = 0.10f;    // attack held this long is no tap
  static constexpr float kStrikes = 0.06f;     // the first box of a swing comes at 0.065 s: from then on letting go gives no second one
  bool on = false, tap = false, swing = false;
  float age = 0, rest = 0;
  // True = he swings now. `charging`, `ready`: his draw.
  bool Step(bool pressed, bool held, bool walks, bool motion, bool charging, bool ready, float dt, bool waits = false) {
    rest = std::max(0.0f, rest - dt);
    age = pressed ? 0.0f : age + dt;
    if (pressed) {
      on = (walks || rest > 0.0f) && !motion;
      tap = true;
      swing = false;
    }
    if (on && !held) {
      on = false;
      swing = tap && charging && !ready;
    }
    if (!swing || rest > 0.0f || waits) return false;
    swing = false;
    return true;
  }
  // Does he break off the swing he stands in? `swing_age` of `length` seconds.
  bool Cuts(bool held, bool pushes, float swing_age, float length) {
    if (on || !held || !pushes || age < kCutAfter) return false;
    on = true;
    tap = swing_age < kStrikes;
    rest = tap ? 0.0f : std::max(0.0f, length - swing_age);
    return true;
  }
};

// The dive kick (hold Down + jump after a double jump) is the game's own, with one touch of his: when it
// bounces off an enemy with a draw ready, the blade glints again, so letting go on the hit is a perfect
// draw. The game allows no attack during the kick, so a draw let go in it waits for the bounce or landing.
struct DiveDraw {
  bool diving = false;
  DrawResult kept = DrawResult::kNone;
  float age = 0;

  DrawResult Step(bool dives, bool bounced, DrawResult d, DrawCharge& draw, const SwordTraits& t, bool awake, float dt) {
    const bool was = diving;
    diving = dives;
    if (dives) {
      age += dt;
      if (d != DrawResult::kNormal && d != DrawResult::kPerfect) return d;
      kept = d;
      age = 0;
      return DrawResult::kNone;
    }
    if (!was) return d;
    const DrawResult k = kept;
    kept = DrawResult::kNone;
    if (k != DrawResult::kNone) return bounced && age + dt <= kTune.dive_early ? DrawResult::kPerfect : k;
    if (bounced && draw.ready) {
      draw.Rearm(t, awake);
      return DrawResult::kReady;
    }
    return bounced && d == DrawResult::kNormal ? DrawResult::kPerfect : d;  // let go on the very hit
  }
};

// A draw let go in the middle of a move (dash cut, rising cut, counter) comes out as soon as the move lets it, as
// good as it was when the button was let go. The next charge then starts as late as after any other draw.
struct KeptDraw {
  DrawResult kept = DrawResult::kNone;
  DrawResult Step(DrawResult d, bool lets, DrawCharge& draw) {
    const bool out = d == DrawResult::kNormal || d == DrawResult::kPerfect;
    if (!lets) {
      if (!out) return d;
      kept = d;
      return DrawResult::kNone;
    }
    const DrawResult k = kept;
    kept = DrawResult::kNone;
    if (k == DrawResult::kNone || out) return d;
    draw.wait = kTune.draw_recover;
    if (draw.charging) {
      draw.held = -draw.wait;
      draw.ready = false;
    }
    return k;
  }
};

// A skill button pressed while he can't act yet: it counts as soon as he can, for a moment.
struct Pressed {
  float left = 0;
  bool up = false;  // Up was held with it
  bool keeps = false;  // a charge let go, not a tap: it waits until the move he is in lets it out
  void Press(bool with_up) {
    left = with_up ? kTune.skill_buffer : kTune.input_buffer;
    up = with_up;
    keeps = false;
  }
  bool Waits() const { return left > 0.0f; }
  bool Use() {
    left = 0;
    return true;
  }
  void Step(float dt) { left = std::max(0.0f, left - dt); }
};

// B: with a side direction the dash cut, with Up the rising cut (sorin_rise_core.h), with Down the counter
// (sorin_counter_core.h), alone the awakened form, and in it his ultimate or the way out. The same on the ground and in the
// air; B alone in the air is the dash cut while neither the form nor the ultimate is ready (sorin_moves.cpp).
// The direction held with the button counts, however long the press has to wait. The stick can also come a moment after the
// button, so B alone waits kPlainWait for it, in the air only kAirWait.
inline constexpr float kPlainWait = 0.10f, kAirWait = 0.05f;
struct SkillPress : Pressed {
  enum class What { kWait, kDash, kUp, kDown, kPlain };
  int side = 0;  // -1 left, 1 right
  bool down = false, air = false;
  bool twice = false;  // pressed again before the first press was over: a very fast double press
  float age = 0;
  void Press(bool with_up, int with_side, bool with_down, bool in_air) {
    twice = Waits() && Alone() && !with_up && !with_side && !with_down && !in_air;
    Pressed::Press(with_up);
    left = kTune.skill_buffer;
    age = 0;
    side = with_side;
    down = with_down;
    air = in_air;
  }
  void See(bool up_now, int side_now, bool down_now) {  // each step: a direction that comes late still counts
    if (!Waits() || !Alone()) return;
    side = side_now;
    down = down_now;
    up = up_now && !side_now;
  }
  void Step(float dt) {
    Pressed::Step(dt);
    age += dt;
  }
  bool Alone() const { return !up && !side && !down; }
  What Which() const {
    if (down && !(air && side)) return What::kDown;  // down and to a side: he crouches; in the air the side counts
    if (side) return What::kDash;
    if (up) return What::kUp;
    return twice || age >= (air ? kAirWait : kPlainWait) - 0.0005f ? What::kPlain : What::kWait;
  }
};
static_assert(kPlainWait + 0.034f < kTune.skill_buffer);  // the wait must end while the press still counts, at 30 FPS too

// A hit on him (TakeDamage). The game can still turn it away inside that call: while he blinks after a
// hit, or for a teammate's swing, which hurts nobody. Only a hit that took HP stops his draw and costs a
// focus pip. hp < 0 = it could not be read: counted as a hit, as before.
inline bool HitLanded(double damage, float hp_before, float hp_after) {
  if (!(damage > 0.0)) return false;
  if (hp_before < 0.0f || hp_after < 0.0f) return true;
  return hp_after < hp_before;
}
// The game's hurt states stop his draw only after a hit that landed (HitLanded) this long ago or less:
// a flinch that took no HP leaves the draw charging.
inline constexpr float kHurtAfterHit = 1.0f;
inline bool HurtStopsDraw(bool hurt, float since_hit) { return hurt && since_hit <= kHurtAfterHit; }

struct Focus {
  int pips = 0;
  int bright = 0;  // the diamonds of the awakened form: they pay for his ultimate (sorin_ultimate_core.h)
  float idle = 0.0f;
  bool awake = false;

  void OnPerfect() {
    if (awake) {
      bright = std::min(bright + 1, kTune.focus_max);
      return;
    }
    pips = std::min(pips + 1, kTune.focus_max);
    idle = 0.0f;
  }
  void OnHurt() {
    int& meter = awake ? bright : pips;
    meter = std::max(meter - 1, 0);
  }
  bool CanAwaken() const { return !awake && pips >= kTune.focus_awaken; }
  bool Awaken() {
    if (!CanAwaken()) return false;
    pips -= kTune.focus_awaken;
    bright = 0;
    awake = true;
    return true;
  }
  void End() {  // the form is over, however it ended
    awake = false;
    bright = 0;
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
  float PerfectPower() const { return 1.0f + kTune.focus_perfect * static_cast<float>(pips); }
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

// Is an enemy at offset (dx, dy) a valid target for the distant cut (`blades`: for the orbiting blades), and how
// good (smaller = better)?
// Negative = not a target.
inline float TargetScore(float dx, float dy, int dir, bool blades = false) {
  if (!std::isfinite(dx) || !std::isfinite(dy)) return -1.0f;
  const float ahead = dx * static_cast<float>(dir);
  const float near = blades ? kTune.blade_near : kTune.far_near, range = blades ? kTune.blade_range : kTune.far_range;
  if (ahead < near || ahead > range || std::fabs(dy) > (blades ? kTune.blade_rise : kTune.far_rise)) return -1.0f;
  return (ahead < 0.0f ? range - ahead : ahead) + std::fabs(dy) * 1.5f;  // whoever is ahead of him comes first
}

inline void BladePos(float cx, float cy, float age, int i, float* x, float* y, int count = kBlades) {
  const float a = age * kTune.blade_spin + 6.2831853f * static_cast<float>(i) / static_cast<float>(count);
  *x = cx + std::cos(a) * kTune.blade_radius;
  *y = cy + std::sin(a) * kTune.blade_radius * 0.6f;
}

// His own sprite animations (p_sorin.opd, tools/build_sorin_art.py); 0..103 are the base game's.
struct Anim {
  int id = 0;
  int ticks = 0;      // whole length, 60 per second
  bool loop = false;
  int next = 0;       // plays after it while he stands still (0 = none)
  int free = 0;       // from this tick on, walking off, jumping, crouching or landing ends it
};
inline constexpr int kAnimCount = 147;
inline constexpr int kDiveBounce = 135;  // a back flip off what his dive kick hit
inline constexpr int kPerfectStand = 109, kPerfectAir = 136, kPerfectCrouch = 137;  // boxes and ticks of 109 / 112 / 114
// The answer of his counter: parry, a slash up, a slash down, on the beats of kCounterBeats.
inline constexpr int kCounterCut = 138;
// The counter's stance, on screen exactly as long as it catches a hit, and how he lowers the sword when nothing came.
inline constexpr int kCounterStand = 140, kCounterAir = 141, kCounterStandEnd = 142, kCounterAirEnd = 143;
inline constexpr bool IsCounterStance(int anim) { return anim == kCounterStand || anim == kCounterAir; }
inline constexpr bool IsCounterEnd(int anim) { return anim == kCounterStandEnd || anim == kCounterAirEnd; }
// His taunt while his ghost dances: the hand goes to his face and he sighs into it, he stays like that, and lowers it again.
inline constexpr int kTauntAnim = 124, kTauntUp = 145, kTauntDown = 146;
inline constexpr bool IsTaunt(int anim) { return anim == kTauntAnim || anim == kTauntUp; }
inline constexpr int kGameTaunt = 25;        // the game's own taunt: it plays this while Up is held
inline constexpr float kTauntWait = 0.35f;  // seconds of holding Up; Up + Y is quicker
inline constexpr Anim kAnims[] = {
    {104, 5, false, 105},    {105, 24, true, 0},      {107, 16, false, 0, 8},  {109, 21, false, 110, 8},
    {110, 33, false, 0},     {111, 10, true, 0},      {112, 13, false, 0, 8},  {113, 12, true, 0},
    {114, 14, false, 0, 8},  {116, 4, true, 0},       {117, 31, false, 0, 15}, {118, 34, false, 0, 16},
    {119, 23, false, 0, 12}, {120, 18, false, 0, 10}, {121, 34, false, 0, 20}, {122, 36, true, 0},
    {123, 19, false, 0, 10}, {106, 7, false, 131},    {108, 16, false, 0, 8},  {130, 18, false, 0, 9},
    {131, 24, true, 0},      {132, 40, false, 0},     {133, 34, false, 0, 16}, {134, 31, false, 0, 15},
    {kTauntAnim, 30, true, 0}, {kTauntUp, 65, false, kTauntAnim}, {kTauntDown, 17, false, 0},
    {kDiveBounce, 33, false, 0},
    {kPerfectAir, 13, false, 0, 8}, {kPerfectCrouch, 14, false, 0, 8},
    {kCounterCut, 27, false, 0, 21},  // free once the second slash is out; it hits by itself, not with his frames
    {139, 20, false, 0, 19},  // the rising cut (sorin_rise_core.h): over with the last hit, then the game's own jump
    {kCounterStand, 30, true, 0}, {kCounterAir, 30, true, 0}, {kCounterStandEnd, 12, false, 0}, {kCounterAirEnd, 12, false, 0},
};
// What he is doing, from the game's own animation (it runs on underneath his poses): the ground flag
// and the logical animation lag behind while a swing or a jump is on.
enum class Stance : uint8_t { kStand, kMove, kCrouch, kAir };
inline Stance StanceOf(int game_anim) {
  switch (game_anim) {
    case 5: case 6: case 13: case 16: case 17: case 22: case 23: case 31: case 36: case 46: case 50: case 52: case 59:
    case 61: case 64: case 66: case 68: case 71: case 95:
      return Stance::kCrouch;
    case 8: case 9: case 10: case 11: case 12: case 18: case 26: case 28: case 37: case 38: case 39: case 40: case 45: case 49:
    case 53: case 56: case 58: case 63: case 69: case 74: case 75: case 96:
      return Stance::kAir;
    case 0: case 7: case 19: case 62: case 65: case 67: case 70: case 94:
      return Stance::kStand;
    default: return Stance::kMove;
  }
}
// The game's own weapon swings: the damage box of a swing goes with its animation.
inline bool IsSwing(int game_anim) { return game_anim >= 62 && game_anim <= 64; }
inline constexpr int kRunStop = 4;  // the game's skid to a halt: he counts as standing

// His draws hit with the boxes of their own frames, so nothing may end one before its `free` tick.
inline constexpr bool IsDraw(int anim) {
  return anim == 107 || anim == 108 || anim == 109 || anim == 112 || anim == 114 || anim == 130 || anim == 136 || anim == 137;
}

inline constexpr const Anim* FindAnim(int id) {
  for (const Anim& a : kAnims) {
    if (a.id == id) return &a;
  }
  return nullptr;
}

// Attack pressed while this pose is on charges without the game's swing, which would break the pose off. Not his
// draws and the sheathing after them: a swing out of those is part of his combinations.
inline bool KeepsMove(int pose) {
  const Anim* a = FindAnim(pose);
  return pose == 116 || (a && !a->loop && !IsDraw(pose) && pose != 104 && pose != 106 && pose != 110 && pose != 132 && !IsCounterEnd(pose) && !IsTaunt(pose) && pose != kTauntDown);
}

// Normal draws on the ground follow each other as one combination.
inline constexpr int kCutChain[] = {107, 108, 130};
inline constexpr float kChainTime = 1.6f;  // a longer pause starts it over

// The pose being shown instead of the game's animation; 0 = the game's own.
struct Pose {
  int id = 0;
  float t = 0;  // ticks
  int follow = 0;  // plays next instead of the table's

  void Play(int anim, int then = 0) {
    if (id == anim) {
      if (const Anim* a = FindAnim(anim); a && a->loop) return;  // keep looping
    }
    id = FindAnim(anim) ? anim : 0;
    t = 0;
    follow = then;
  }
  void Stop() { *this = {}; }
  // `length` = ticks of this animation in the sprite file, 0 = the table's.
  void Step(float dt, bool standing, int length = 0) {
    const Anim* a = FindAnim(id);
    if (!a) return;
    const int ticks = length > 0 ? length : a->ticks;
    t += dt * 60.0f;
    if (t < static_cast<float>(ticks)) return;
    if (a->loop) {
      t = std::fmod(t, static_cast<float>(ticks));
    } else if (a->next && standing) {
      id = FindAnim(follow) ? follow : a->next;
      t = 0;
      follow = 0;
    } else {
      Stop();
    }
  }
};

// The taunt is over: his hand comes down, from where it was if it had not reached his face yet.
inline void LowerHand(Pose* p) {
  const float raised = p->id == kTauntUp ? p->t : 99.0f;
  p->Play(kTauntDown);
  p->t = std::max(0.0f, static_cast<float>(FindAnim(kTauntDown)->ticks) - 1.0f - raised);
}

// Where the game's own animation is while a pose covers it.
struct Under {
  int anim = -1;
  float t = 0;         // ticks
  bool fresh = false;  // it began under the pose
  void See(int now, bool posed, float ticks) {
    if (now != anim) {
      t = 0.0f;
      fresh = posed;
    } else if (!posed) {
      t = ticks;
      fresh = false;
    }
    anim = now;
  }
  void Step(float dt) { t += dt * 60.0f; }
  // The tick it goes on from after the pose, -1 = start it from its top. An attack that ran before the
  // pose goes on (22, 23 = the slide), and so does a jump (11): he must not take off again in mid-air.
  int Resume(int now, int length) const {
    if (now != anim || !(now == 11 || (!fresh && (IsSwing(now) || now == 22 || now == 23)))) return -1;
    return std::clamp(static_cast<int>(t), 0, std::max(length - 1, 0));
  }
};

// The end of a move gives way to what he does next. `from` = his stance when it began, `swing` = the
// game began a normal swing since then (its hit would stay hidden behind the pose).
inline bool GivesWay(const Pose& p, Stance from, int game_anim, bool swing) {
  const Anim* a = FindAnim(p.id);
  if (!a || a->loop) return false;
  if (swing && !IsDraw(p.id)) return true;
  if (p.t < static_cast<float>(a->free)) return false;
  // Letting go of Down doesn't hide that his counter is over.
  const auto level = [&](Stance s) { return s == Stance::kMove || (p.id == kCounterStandEnd && s == Stance::kCrouch) ? Stance::kStand : s; };
  const Stance now = StanceOf(game_anim);
  return swing || level(now) != level(from) || (now == Stance::kMove && game_anim != kRunStop && game_anim != kGameTaunt);
}

// World to window: the camera shows view_w x view_h units / zoom from (cam_x, cam_y), and the
// picture sits letterboxed in the middle of the window. win_x / win_y / win_w / win_h: the area the
// view is fitted into, the whole window or, at another aspect ratio, the game's picture in it
// (src/widescreen_core.h).
struct View {
  float cam_x = 0, cam_y = 0, zoom = 1, view_w = 1920, view_h = 1080;
  float win_x = 0, win_y = 0, win_w = 1920, win_h = 1080;
  bool Valid() const {
    return std::isfinite(cam_x) && std::isfinite(cam_y) && zoom > 0.01f && zoom < 100.0f &&
           view_w > 0 && view_h > 0 && win_w > 0 && win_h > 0;
  }
  float Fit() const { return std::min(win_w / view_w, win_h / view_h); }
  float Scale() const { return zoom * Fit(); }  // window pixels per world unit
  float X(float wx) const { return win_x + (win_w - view_w * Fit()) * 0.5f + (wx - cam_x) * Scale(); }
  float Y(float wy) const { return win_y + (win_h - view_h * Fit()) * 0.5f + (wy - cam_y) * Scale(); }
};

}  // namespace harmony::sorin
