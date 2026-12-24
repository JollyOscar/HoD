# Harmony of Despair — Mechanics & Tech Reference

Researched 2026-12-17 from community guides, speedrun notes and forum testing (sources at the end), then
cross-checked against this repo's data dumps and recompiled code. Each claim is tagged:

- **[data]** verified from the game files in this workspace
- **[code]** verified from the HarmonyRecomp source or recompiled game code
- **[community]** reported by players; reliable but not verified here
- **[disputed]** players disagree, or it's only a theory

---

## 1. Core rules

- Stages are timed at 30 minutes. Up to 6 players online. **[community]**
- **Death → Skeleton form.** A dead player leaves a grave and keeps playing as a skeleton with a limited moveset.
  The stage ends when *all* players are skeletons. Each death is reported to cost the stage timer time
  (commonly cited as 3 minutes). **[community]**
- **Water of Life** revives a skeleton. It comes from **blue chests**, which only matter online; there are 3–6 per stage (Ch10 has 6). **[data]**
- **No XP levels.** Characters grow through *mastery*: using subweapons, spells, souls and glyphs, or collecting
  copies of them, which raises stats. Characters differ in whether use or copies drive growth. **[community]**
  The mod's `mastery_exp_mult` slider (default 5×) and Jonathan's 2× subweapon boost act on this system. **[code]**
- **Drops are character-specific.** Gear, spells, souls and so on only drop for the character you're playing. **[community]**
- The original Xbox 360 game runs its logic at a fixed **60 FPS**. **[code]** (`framerate_fixes.cpp`)

## 2. Movement tech

### Triangle jumping
Dive-kicking off walls and surfaces as quickly as possible. It's the fastest ordinary movement for every character except Richter. **[community]**

### Short vs long jump kick
A jump kick that starts close to the ground lands you on your feet, ready to act. One that starts higher
has a **landing-recovery period** in which you can't act. That recovery period is what most glitches exploit. **[community]**

### Corner boost / ledge boost
Dive-kick into the **last pixel of a ledge** and you keep dive-kick speed until you hit the ground. Some boosts
depend on the sub-pixel position: two attempts that look identical can work or fail. It's the fastest movement for every character except Jonathan. **[community]**
Holding a **diagonal toward the ledge** (not straight down) during a backdash keeps you landing back on the ledge
(the "ledge-BDC"). **[community]**

### Acceleration glitch (wall riding, out of bounds)
**Trigger condition:** on the **last frame** of landing recovery (after a long fall or long jump kick), the character goes
from "on floor" to "not on floor". That happens either because the recovery slide carried you exactly off the edge on that
frame, or because the platform vanished under you on that frame. Most triggers also need a **jump on the exact frame**
you leave the edge. **[community]**

Once triggered, the character flies sideways at high speed and is still affected by gravity. Landing on a floor ends it.
Hitting a wall and staying airborne makes you **ride up the wall**. Riding into a large ceiling makes the game hunt for a
valid floor, then push you **inside the wall**. There you're forced to crouch and pushed left at a constant speed; slide kicks
push you right, and escapes happen when part of your body re-enters a valid area. **[community]**

| Trigger | Who | How |
| --- | --- | --- |
| Puppet Master | Soma | Throw a puppet onto a *moving* platform, then do a long straight-down jump kick so the warp happens mid-kick. The easiest trigger. |
| Falling slide | all | Fall a long way onto a rising or horizontally moving platform and steer so the slide ends exactly at its edge. |
| Long jump kick | all with a jump kick | Diagonal long kick so the recovery slide ends at the exact edge, then jump on the exact frame you leave it. Very hard. |
| Sonic Strike / Danger Knee | Jonathan | The whole move must end at the exact edge, then double jump immediately. Doesn't work on small platforms. |
| Magnes recovery | Shanoa, Julius | The landing after a magnes release has the same recovery; touch no walls between release and landing. Julius's jump-kick recovery is too short, so he has to use this. |
| Spin Kick | Richter | On the rotating platforms in Ch. 2/4; no jump needed because the platform disappears. |
| Red blocks | Soma | Long straight-down jump kick onto a Ch. 3 red block **while facing left**. |
| Small characters | Fuma, Maria | Fit under low ceilings where a taller character can't fall far enough for a long kick. |

Notes:
- **Analog stick aiming:** the stick aims the jump-kick angle (the D-pad doesn't). Near-vertical kicks can trigger on 1-block platforms. **[community]**
- **Actions that end a wall ride:** jump kick, puppet throw, Whip Tackle, guard, Turtle Guard, getting hit. **[community]**
- **Online display:** other players' screens wrap a glitching player across the map edges. Their "fly-through" hits deal no damage,
  they can start boss fights early, and they can't open chests while they're off-map. **[community]**
- Known useful spots: Ch. 4, 5, 6, 7, 10 (the "glitch city" boss skip and the Medusa/Reaper skips), and Ch. 11 (Ryukotsuki room). **[community]**

### Other tech
- **Backdash cancel (BDC):** a backdash cancels a subweapon, and crouching cancels a backdash. Put the subweapon on down+special and alternate. Used heavily with R. Dagger by Simon/Soma/Julius, and by Charlotte. **[community]**
- **Damage boosting** through hazards using hit invincibility. **[community]**
- **Kick bouncing** off enemies and allies, Soma's **Yorick** skull bounce, the **Medusa** soul for long gaps, and Alucard's **Mist** for ledges just out of reach. Charlotte can't kick bounce. **[community]**
- **Julius Omnia cancel:** cancel Omnia with a BDC or a whip and buffer the next one within single-digit frames. **[community]**
- **Charlotte infinite heal:** once Heal restores more than 40 HP, Astral Ring (which turns MP cost into HP cost) makes it net-positive. **[community]**
- **Charlotte has no dive kick in vanilla**, so no corner boosts or acceleration triggers. The mod adds one (`charlotte_dive_kick`). **[code]**

## 3. Drops, luck and chests

### Enemy drops
Measured with Gambler's Glasses (which show live percentages in the compendium): **[community]**
- Each point of LCK adds a flat **+0.1%** to an item or soul drop chance.
- Thief Ring and Ebisu Raiment have the same effect. Each adds roughly base chance × rarity stars ÷ 2, plus
  +0.05% per LCK point, and they **compound** when calculated one after another.
- Values are rounded to 0.01%.

### Chest contents are rolled when the stage loads
- Emulator save-state tests show chest contents are **fixed at stage load**. Swapping luck gear mid-stage changes nothing.
  Speedrunners also see identical drops from frame-identical runs. **[community]**
- Whose luck counts in multiplayer, and whether luck at load time affects chests at all, is **[disputed]**.
- Listed items the opener's character **can't use** are dropped from the chest's list before the roll, and their share goes to
  the chest's random pool (split evenly over the pool items that character can use). **[code, vanilla data reference]**
  This is why the same chest gives different things to different characters, and why `patchers/gear.py` keeps
  custom gear out of every pool (its pool switch is off) and `drops.py` caps how much Hard+/Legend additions shrink
  each character's pool (`drops.max_pool_loss`, 10%).
- **Chest table structure [data]** (from `specs/vanilla_catalog.json`, 442 chests across 24 stage files):
  - Explicit drops are `(type, id, weight)` with **weights in tenths of a percent**. 76 chests' explicit weights sum to exactly 1000.
  - 252 chests have no explicit drops, only `pool_a`/`pool_b` references to shared pools.
  - The rest have partial lists (e.g. one Gold entry worth 250 = 25%). The remaining share falls to a pool the game adds
    at chest setup (`sub_823A9CD0`) for the opener's character, picked evenly. **[code, bot-measured 2026-12-19]**
- **Gold chests** give a drop to every player, whoever opens them. **[community]**
- The forum theory that a chest "checks the most common item first, then works down the list" is **unverified**.
  The per-mille weights suggest a single weighted roll.

### Boss souls
Soul Eater Rings change the soul rate *shown* in the compendium, but boss souls behave like boss-chest drops. Players think
the compendium value is a leftover from development. **[disputed]**

### Multiplayer chest duplication
Opening a chest at the same moment as another player, with the right lag, has been reported to give extra copies.
It was always unreliable because it depends on network timing. **[community]** The mod makes it reproducible with
timing windows (`chest_dupe_mode`, `boss_chest_sync_mode`). **[code]**

## 4. Damage and stats

- Charlotte's spell damage scales with her **total number of spells known**. Copies raise how much she gets from INT and from that total. **[community]**
- Character "stats" mostly come from **weapons** scaling with mastery, not from the character itself. **[community]**
- Menace takes about 2× damage on the head and knees and 3× on the heart on Normal, with lower multipliers on Hard. Claihm's special on a petrified Wraith is the highest single hit reported (about 2196). **[community]**
- Hard mode stage multipliers are 6 floats per stage file (Ch1 Hard: `[4.0, 4.0, 1.0, 2.75, 4.0, 2.0]`). **[data]** See `MODDING_CONTEXT.md`.

## 5. Frame rate and tech (why tech is harder at high FPS)

**How the recomp runs the game [code]:** the game measures each frame's real duration and passes it to objects as `dt`
(objects usually multiply by 60 to get "60 FPS frames"). Physics uses explicit Euler: `x += vx * dt`. A few counters still add
1 per frame; upstream fixed those in `framerate_fixes.cpp`.

**Why glitches get harder above 60 FPS:** the acceleration glitch, corner boosts and ledge tricks all depend on a
**one-frame** event: the frame where recovery ends and the character leaves the edge, plus a jump on that same frame.
At higher FPS, frames are shorter and smaller steps:

| FPS | Frame length | Position window (edge crossed during the final frame) | Jump input window |
| --- | --- | --- | --- |
| 30 | 33.3 ms | 2× wider than 60 | 2× wider |
| **60 (console)** | **16.7 ms** | **vx / 60** | **16.7 ms** |
| 144 | 6.9 ms | 2.4× narrower | 2.4× narrower |

So at 144 FPS, both the slide-distance window and the jump-timing window are about 2.4× tighter than on console.
That matches what your friends reported ("really hard on higher frames still").

**What the mod does now (`tech_fps_mode`, `mod_tiers.cpp` ~L3833) [code]:**
1. On the landing frame after a dive kick or hard fall, it adds `vx × (target_dt − dt)` to x once.
2. On the first frame of a slide, backdash or hard landing, it adds the extra slide distance that explicit Euler gives at 60/30 FPS.
3. On the first frame of a jump or double jump, it matches the 60 FPS jump apex.

These make **distances** match 60 FPS, but they **don't widen either one-frame window**. The edge still has to be crossed within a
6.9 ms frame, and the jump still has to land in that same frame. That's consistent with the friend report that it did nothing or
made it worse: fix 1 shifts where the slide ends without making the timing easier.

**Options, from simplest to best:**
1. **Play tech runs at a 60 FPS limit** (F6 → Graphics). That's exact console behavior and needs no code.
2. **A "60 Hz tech window" assist:** at the end of landing recovery, treat the floor-to-air transition and the jump press as
   simultaneous if they happen within 1/60 s of each other (or 1/30 s for 30 FPS feel). That restores the console's
   timing window at any FPS without changing distances. It needs locating the recovery-end and jump-input handling
   in the player state machine (states 15/17–22 already identified in `mod_tiers.cpp`).
3. **Fixed 60 Hz player physics:** run the local player's movement integration in fixed 1/60 s steps with an accumulator, and interpolate
   for rendering. It's the most faithful option, but the most invasive and the hardest to keep in sync online.

## 6. Open questions the recomp can now answer

The community's research stalled because nobody could reverse-engineer the game's code. We have it as compiled C++ (`generated/`),
so these can be settled by reading the code instead of running thousands of farming runs:
- ~~The exact chest roll~~ **Answered [code, bot-measured 2026-12-18]:** `sub_823AA6D8` makes ONE roll in `0..max(10000, sum)`. The chest's own list is loaded with weights x10 (stage-file weights are per-mille), filtered to items the opener's character can use, and LCK adds to equipment weights (`+308`). A roll past the list picks uniformly from the chest's pool (`pool_a`/`pool_b`). Chest colour is the type byte (record lead byte 3, object `+240`): 0/6 brown, 1 green, 2 red (fixed gold), 3 blue, 4 boss (gold chest, appears when the boss dies), 5 purple.
- **How chest loot reaches a player [code, bot-measured 2026-12-19]:** after the roll, the chest posts event 260
  (`+20` global item id, `+24` flag) to the player object, handled by `sub_82460F40`. Every client rolls for its own player
  and the event is mirrored to that player's copy on the other clients; only the local player's copy grants. Gold goes
  through `sub_823C9C98` (gold value), Water of Life sets player `+2684` (held revive item, not inventory), flagged
  categories go to `sub_8245B100`, everything else to `sub_82459050` (inventory add, return address `0x8246112C`, which
  is where the loot feed listens).
  The handler first asks the character module "dying?" (vtable +156, byte +596) and "skeleton?" (+168, byte +597) and drops
  the item on either: in the original game a dead player's own roll is lost. The mod lets chest items past (`dead_loot.cpp`). **[code]**
- **Blue chests are Water of Life chests in co-op [code, bot-measured 2026-12-19]:** when a blue chest (type 3) sets up its
  list (`sub_823A8CD0`, state 1) and `sub_8243F6D0()` is true (a session with more than one player), the game drops the
  stage file's list and gives the chest one fixed entry, gid 2343 = Water of Life. Solo, blue chests roll their own table.
  So blue-chest table edits (e.g. the Hard+/Legend boosted blue lists) only show up in solo; online every blue chest is a
  Water of Life, on every difficulty. Purple, green, brown, red and boss chests keep their tables online.
- **Brown chests are not food-only [bot-measured 2026-12-19, vanilla data]:** a Ch1 Normal brown chest is 25% 100G (its
  stage-file entry: gold id 3; Ch2 Hard has a 500G bag, gold id 4), otherwise an even pick from a 21-entry pool: 12 foods (Hamburger, Milk, Hot Dog, ...)
  and 9 starter armour pieces (Sandals, Bandana, Pendant, Cape, ...). The mod keeps brown chests vanilla on purpose.
  The test build logs the full list of every roll (`[test] chest roll entries type N: ...`).
- **Brown chests can be mimics:** opening one wakes an enemy instead of giving loot **[player, bot-measured 2026-12-22: 920 HP on Ch1 Legend]**. In code, a chest linked to another
  object (chest+352) sends it event 521 and goes to state 8 without the loot roll (`sub_823A8F78`); the test build logs it as
  `[test] chest is a mimic`. **[code]**
- In multiplayer, whose LCK is used for chests and boss souls.
- The skeleton timer penalty and Water of Life limits per stage.
- The mastery formulas per character.

## Sources
- petrie11111, *Acceleration Glitch FAQ* v1.1 (2011): https://www.supercheats.com/xbox360/walkthroughs/castlevaniaharmonyofdespair-walkthrough04.txt
- Speed Demos Archive run notes: https://speeddemosarchive.com/CastlevaniaHD.html
- HoD wiki, Tricks and Hints: https://harmonyofdespair.fandom.com/wiki/Tricks_And_Hints
- GameFAQs, "Luck Revealed": https://gamefaqs.gamespot.com/boards/997663-castlevania-harmony-of-despair/59558768
- GameFAQs, "Luck explanation": https://gamefaqs.gamespot.com/boards/632799-castlevania-harmony-of-despair/73724847
- GameFAQs, PS3 emulator save-state test: https://gamefaqs.gamespot.com/boards/632799-castlevania-harmony-of-despair/80890403
- GameFAQs, damage and luck research thread: https://gamefaqs.gamespot.com/boards/997663-castlevania-harmony-of-despair/80147193
- GameFAQs, gold chest duplication: https://gamefaqs.gamespot.com/boards/632799-castlevania-harmony-of-despair/61425960
- Wikipedia: https://en.wikipedia.org/wiki/Castlevania:_Harmony_of_Despair
