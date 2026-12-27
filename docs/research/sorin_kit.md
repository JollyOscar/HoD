# Sorin's kit: what is there, what is missing, and ideas to finish it

2026-12-25, `main` at 5d3c0e4 (v3.2.11). A design proposal, not a plan anyone has agreed to.

**How sure:** everything under "What he has" was **read in the code** and the merged pull requests, not measured in the game.
The ideas are **guesses** about what would work; none was prototyped. Every number in this file is a **proposal for Dennis**,
who decides Sorin's balance (issue #141). Nothing here changes the game.

## Short version

Sorin plays well and looks finished. What he lacks is mostly around the fighting, not in it:

1. **He never grows.** Every other character gets stronger by finding skills and levelling them (to 9, and to 15 since v3.2.9).
   Sorin starts with all four of his skills at full strength and only his swords improve. This is the biggest gap.
2. **Half his gear page does nothing.** His Y hand never swings (Y is his distant cut) and the four B slots on Offensive Gear stay empty.
3. **Nothing teaches his moves in the game**, and the perfect draw is the move his whole balance rests on.
4. **Two achievements can't be earned with him**, and he has none of his own.
5. Smaller: no defensive tool of his own, the awakened form changes numbers but no moves, focus has one use, his voice is Alucard's.

Recommended order, cheapest and most useful first:

| # | What | Effort | New art or sound | Host-synced |
| --- | --- | --- | --- | --- |
| 1 | A move list page for him in F6 > Character, and a short line in the bio | small | no | no |
| 2 | Hide his dead Y-hand row, or give it a job (Y-hand sword powers the distant cut) | small | no | no / yes |
| 3 | Two or three achievements of his own, one unlocking an aura | small to medium | aura drawn in code | no |
| 4 | **Valcrest Techniques**: his skills level up with use, and new ones drop as loot into his B slots | large | a few poses, sounds | yes |
| 5 | Counter draw, a parry from the sheath | medium | 2-3 poses, one sound | yes |
| 6 | Awakened finisher and a second use for focus | medium | effects in code, one sound | yes |
| 7 | His own voice lines | medium | new recordings | no |

Ideas 4 to 6 change combat, so they need Dennis's go-ahead and his numbers before anyone builds them.

## Where he comes from

Sorin Valcrest is the mod's own character, not one from another Castlevania game (bio in `patchers/sorin_gear.py`: the last
heir of a hunter family, "he draws once, expects it to be enough, and is insulted when it is not"). So "complete" can't mean
"like his source game". This file measures him against two things: the kits of the game's eleven characters, and his own
idea, a swordsman built around one well-timed draw.

## What he has today

| Part | What | Where |
| --- | --- | --- |
| Basic attack | the game's own katana swing (Soma's module), any of his swords | `sorin_slot.cpp`, `sorin_gear.cpp` |
| Quickdraw | hold X, let go; on the glint = perfect draw (2.2x, three cuts, +1 focus, MP back) | `sorin_moves_core.h` `kTune`, `kPerfectBeats` |
| Distant cut | Y, 10.5 MP: a slash opens on the nearest enemy ahead, up to 260 px | `kTune.far_*`, `kFarBeats` |
| Dash cut | B, 7 MP: slide through enemies, no damage taken while dashing, the cut lands after | `kTune.dash_*`, `kDashBeats` |
| Orbiting blades | Up+Y, 16 MP: four blades circle 4 s, press again to fire them | `kTune.blade_*` |
| Awakened form | B without a direction with 5 focus: 1.20x damage, 0.85x charge time, 6 MP/s, half the MP back per perfect draw, own colours and aura; B twice ends it | `kTune.awake_*`, `Aura` |
| Ultimate, Final Draw | awakened, 5 bright diamonds from perfect draws, then B without a direction: 7.5x ATK in 7 hits over 2 s, unhurt, ends the form | `sorin_ultimate_core.h` |
| Focus meter | 5 pips from perfect draws, lose one when hit or after 12 s idle | `Focus` |
| Dual crush | with any partner: sixteen cuts, the screen shatters | `sorin_crush*.{h,cpp}` (#89, #90) |
| Movement | the game's own: double jump, slide, backdash, dive kick, plus a draw off the dive kick's bounce | #94 |
| Taunt | hold Up: his ghost dances | `sorin_ghost_core.h` (#88) |
| Gear | 30 swords (5 legendary with +1 / +2, 5 blunt), 11 armour pieces, the Yamato, Soma's and Alucard's one-handed swords | `patchers/sorin_gear.py`, `sorin_gear_core.h` |
| Per-sword traits | each sword changes draw power, charge time, reach and MP back | `kDrawTraits` |
| Art | his own sprites for every animation, menu pictures, portrait, sword pictures | `tools/sorin_art/`, #57, #70, #85, #97 |
| Sound | a sound per sword, skills, awakened form, dual crush, taunt music; voice made from the game's Alucard lines | `sorin_sound*`, `sorin_voice_core.h` (#92) |
| Loot | own pity counter, own drops, Yamato from Legend Boss Rush | #82, #87 |

Open at the time of writing: #141 (his balance, from recorded play, Dennis's call) and #143 (palette previews).

## The gaps

### 1. No growth through skills
- Every character in the game grows by **mastery**: using or collecting subweapons, spells, souls, glyphs, spirits or beasts
  raises their stats and some weapons' attack (`docs/HOD_MECHANICS_AND_TECH.md` §1, `mastery_growth.cpp`).
- Sorin can't use any skill item (`sorin_gear.py`: "Subweapons, spells, souls, glyphs...: none"), so none of that happens for him.
  His four skills are full strength from the first minute and his only progression is finding better swords.
- The skill levels 10 to 15 of v3.2.9 leave him out (`skill_levels_core.h`, `Has`), and the balance model's draft for him has `"skills": []`
  (`mod_workspace/balance/sorin_draft.json`).
- His character record is a copy of Soma's and keeps Soma's mastery list (bytes 136-137 and the list after byte 140;
  `patch_character_record` doesn't touch them). Not checked what the game does with that list for him.

### 2. Gear slots that do nothing
- Y and B are hidden from the game while he plays (`sorin_moves.cpp`, hook on `sub_824451B0`), so a sword in his Y hand never swings.
  #61 made the Y hand work before his skills took the button in #64. Not checked whether the Y-hand sword's stats still count.
- The box of four B slots on his Offensive Gear page is always empty, because he can't hold souls (seen in #140's screenshot).

### 3. Nothing in the game explains him
- His inputs are only in the patch notes. Nothing in the game says that holding X does anything, where the glint is, or what the awakened form needs.
- His balance assumes perfect draws ("the timing is what makes him strong", #100). A player who never learns the timing plays a character
  about 25% below the cast on Legend (#100's table, careless play).

### 4. Achievements
- "Past the Limit" (a skill to level 15) and "Full Power" (spells or subweapons of one character to 9) can't be earned with him
  (`achievements_core.h` says so for Full Power). Soma has an achievement of his own ("Soul Keeper"); Sorin has none.

### 5. Smaller gaps
- **Defence and getting around:** other characters have something of their own (Alucard's Mist and shield, Soma's Medusa and Yorick,
  `HOD_MECHANICS_AND_TECH.md` §2). Sorin's only one is the dash cut's untouchable moment.
- **Awakened form** is numbers and colours: the same moves, a bit stronger and quicker. No move of its own.
- **Focus** has one use: paying for the awakened form. A full meter has no other reason to keep it full but 2% per pip.
- **Voice:** the game's Alucard lines, lowered (`sorin_voice_core.h`). Good, but not his.
- **Free inputs:** Down+Y and Down+B do the same as Y and B today (`sorin_moves.cpp` only looks at Up).
- `CLAUDE.md` "Status" still says new characters are out of scope. That line is from before Sorin.

## Ideas for each gap

Effort: **small** = a day or less of one session, no new hook. **Medium** = a new hook or a new move with bot tests. **Large** = several PRs.

### Gap 1: growth

**1a. Valcrest Techniques as real items in his B slots (recommended, large).**
His skills become items, like Soma's souls: they drop for him, sit in the four B slots, and level up. He starts with the four he has
today, so nothing is taken away; new ones (ideas under 1c) drop on Normal, Hard and the DLC chapters, like other characters' skills.
- *How:* append records to `soulset.dat` (SOUL, 60 bytes; ids 90 and up are free: `kSouls = 90`, soul gids run 1651..1850) with only his
  character bit, the way `sorin_gear.py` appends his swords. The B slots are soul slots because he runs on Soma's module, so the
  equipment page and the save already handle them. `sorin_moves.cpp` reads which technique sits in which B slot instead of fixed buttons.
- *Levels:* souls level by copies (`skill_levels_core.h`, `ByCopies`). Two ways: keep that (find a technique again to raise it, 9 copies,
  then 12 / 15 with Hard+ / Legend), or count use in the save's experience slots like subweapons. Copies is closer to the game and needs
  no new counting; use feels closer to "practice the draw". Proposal: by use, with the level read by `skill_levels`.
- *Growth:* each level raises its power a little (proposal for Dennis: the same step the game gives other skills), and the record's
  stat gains give him mastery growth like everyone else.
- *Risks:* proven here only for other categories (the retired +1 / +2 skills of v3.2.6, `retired_skills_core.h`). Soma's module may try to
  cast a soul in a B slot by itself; his button hook hides B already, but this needs a prototype first. The save's per-character gear and
  experience slots (`GearAt`, `XpAt` in `retired_skills_core.h`) for a 12th character were not checked. Item ids are save data: append only.
- *Art:* none for the items (soul icons are numbers in the record; a few new menu icons like the Yamato's would be nicer). New techniques need poses.

**1b. A mod-side "Arts" page instead of game items (medium).** His techniques level by use in a file of the mod's own
(`user_data/mod_sorin.toml`, local, saved with `safe_file.h`), shown on an F6 > Character page. No new records, no save changes, no risk to the
game's menus. Weaker: the B slots stay empty, other characters' mastery and achievements still don't see it, and it is local only
(fine, because only his owner's PC works out his damage, #79).

**1c. New techniques to find** (each needs poses and a sound; numbers for Dennis):
- *Rising draw* (in the air, draw upward, lifts him a little): an answer to flying bosses and the vertical rooms.
- *Thousand cuts* (hold Y): a flurry in place that costs MP while held; for groups.
- *Severing step* (B in the air): an air dash cut, which also helps him get around.
- *Moonlit sheath* (passive in a B slot): perfect window a few frames longer. Helps new players, costs a slot for experts.
- *Blood price* (passive): a perfect draw heals a little HP instead of giving MP back.

### Gap 2: dead gear slots

**2a. Hide the Y-hand row (small).** Like v3.2.11 did for the empty RB row: clear that slot's bit in the mask at byte +40 of his record
(`patch_character_record`), if the Y hand is one of the 15 slots there (not checked). Cheapest, and honest. Check first whether a Y-hand sword's stats count, because that would remove a hidden bonus.

**2b. Y-hand sword powers the distant cut (small to medium).** The distant cut uses the Y-hand sword's attack and look, X stays the draw.
Two swords to pick, a reason to collect more. Host-synced: no (owner's PC works out his damage). Risk: one more number to balance.

**2c. Sword swap (medium).** Down+Y swaps the X and Y swords, with a quick resheathe. Fits "one draw per sword", but needs a gear write in
the game's save memory while playing, which nothing in the mod does yet.

**B slots:** filled by 1a. With 1b they stay empty: then hide that box too, if the slot mask allows it.

### Gap 3: teaching

**3a. Move list (small, recommended first).** An F6 > Character section shown while playing him: each input, MP cost, what focus does.
Plain ImGui like the other F6 pages. Also add one line to his bio: "Hold attack and let go on the glint."

**3b. Practice glint (small).** An F6 > HUD option that draws a small ring filling up to the perfect moment over his sheath. Off by default,
local only. Gives new players a way in without making experts stronger.

**3c. Draw tally (small).** The stage results card (`run_stats`) adds his perfect draws out of all draws. Players see their timing improve.

### Gap 4: achievements

**4a. Two or three of his own** (rules in `achievements_core.h` `kInfos`, local only):
- *One Draw:* finish a boss with a perfect draw.
- *Unbroken:* five perfect draws in a row without being hit.
- *Nothing to Discuss:* clear a chapter on Hard+ using only quickdraws and his skills (no normal swings). Harder to track; drop it if so.
One of them could unlock a new aura (a drawing function in `card_aura`'s `art`, an `Id`, a line in `kLooks`: no image files).

**4b. Let the two blocked ones count** once 1a gives him levels: add his techniques to their rules.

### Gap 5: smaller ones

**Counter draw (medium).** Down+B (free today): he holds a guard stance for about 0.3 s; a hit in that moment is blocked and answered with a
draw at no MP. Uses the dash's "ignore this hit" path (`OnTakeDamage`). Risks: co-op (enemy hits are decided on whose PC?), and Dennis may find
a parry too strong. Art: a stance and a counter pose, one sound.

**Awakened finisher (built, see Final Draw above).** Up+B while awakened, today "end it", becomes *Final Draw*: one big cut, power growing with the time left,
then the form ends. Effects can reuse the perfect draw's rift drawn bigger (`sorin_moves_fx.h`). One new sound.

**Second use for focus (small to medium).** Spend one pip, by holding Y a moment, for a distant cut that lands two slashes; or let focus
lower MP costs. Either way the meter matters outside the awakened form. Numbers for Dennis.

**Own voice (medium, needs recordings).** A few short lines of his own, recorded by someone who agrees to it, played instead of the borrowed
Alucard clips. The current voice works, so this is polish. Never ship lines cut from another game.

**Doc line (small).** Update `CLAUDE.md` "Status" about new characters.

## What this file does not decide

- **Numbers.** Every power, MP cost, timing and level step here is Dennis's call (#141). He asked to judge Sorin from recorded play,
  so new moves are best measured the same way before numbers are set.
- **Which ideas to build.** Alex and Dennis pick. If 1a is picked, a prototype of one technique record in a B slot comes first, because
  everything else in 1a depends on the game accepting it.
