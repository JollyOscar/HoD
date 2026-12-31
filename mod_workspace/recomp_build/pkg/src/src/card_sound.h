// The jingles of picked up enemy cards (cards.cpp says when they play) and the chime for a 6-star drop (mod_extras.cpp).
//
// Original clips made by tools/gen_card_pickup.py and gen_six_star_drop.py and kept in mod_workspace/mod_assets/; build_mod.py copies
// them to <game data>/data/hrmod/. A file of the same name in user_data/hrmod/ wins. Without the file, Ready() is
// false and the game's item sound plays.
#pragma once

#include <cstdint>
#include <filesystem>

namespace harmony::card_sound {

// Startup: a worker thread decodes the clips and opens the audio device, so that playing one later
// reads no file and allocates nothing.
void Init(const std::filesystem::path& user_data_root, const std::filesystem::path& game_data_root);
void Shutdown();

// Any thread: this kind (cards_core.h Kind) has a clip and it can be played.
bool Ready(uint32_t kind);

// Any thread: plays the kind's clip at the sound effect volume. Only one sounds at a time and the rarer one wins.
void Play(uint32_t kind);

// The chime for a 6-star drop, the player's own or a teammate's; the gold card jingle without its file. It is the
// rarest of these sounds: it fades the others out, they wait for it, and it never sounds twice at once.
bool SixStarEnabled();
void SetSixStarEnabled(bool on);
// Any thread: plays it (if ticked) and keeps the level-up jingle quiet meanwhile.
void PlaySixStar();
bool SixStarPlaying();

// Any thread: an achievement is unlocked. Goes before the card jingles; quiet while the 6-star chime plays.
void PlayAchievement();

// Any thread: the lobby countdown (lobby_countdown.h): the bell as it starts, the tick of its last seconds.
void PlayCountdown(bool tick);

// Game thread: the game set the volume (0..127) of one of its sound categories.
void OnCategoryVolume(uint32_t category, uint32_t volume);

}  // namespace harmony::card_sound
