# Research

Finished research on the game and the mod, for everyone working here and their Claude sessions. **Look here before you research
something again, and add your own when you finish it.** Every report is a snapshot: check its date and commit, and trust the code where they differ.

## Reports in this repo

| Topic | File | Date | Read it for |
| --- | --- | --- | --- |
| Putting Hard+, Legend, Boss Rush, Endless and the randomizer in the game's own menus | [native_menus/report.md](native_menus/report.md) | 2026-12-23 | The plan, a hook table, risks. Four background notes sit beside it |
| Other aspect ratios (16:10, 21:9, 32:9): what works, what breaks at each, what the PC must check | [widescreen.md](widescreen.md) | 2026-12-25 | Back buffer sizes per setting, which overlays use the window and which the picture, open questions, a screenshot list |
| How the game's menu pages work | [chapter select and lobbies](native_menus/chapter_difficulty_lobby_screens.md), [main menu, text, input](native_menus/main_menu_internals.md) | 2026-12-23 | Page numbers, object layouts, where difficulty and chapter are stored |
| How the mod starts and syncs its modes | [native_menus/mod_side_modes_and_hooks.md](native_menus/mod_side_modes_and_hooks.md) | 2026-12-23 | Launch code, packets, lock and thread rules |
| How other recomps and ports add menu entries | [native_menus/precedents_and_game_menu_flow.md](native_menus/precedents_and_game_menu_flow.md) | 2026-12-23 | Precedents with links, known pitfalls |
| Typing with a controller: where text is asked for, how Dear ImGui and the SDK handle the pad, the on-screen keyboard | [controller_text_input.md](controller_text_input.md) | 2026-12-25 | Which boxes exist, why A and B failed, key ownership, what is left for the PC |
| Gear and difficulty scaling in other games, and what HoD players say | [gear_scaling_in_other_games.md](gear_scaling_in_other_games.md) | 2026-12-23 | Kill-time targets, defense formulas, bad-luck protection |
| Boss Rush and Endless going straight to the next stage, without the lobby | [lobby_skip.md](lobby_skip.md) | 2026-12-25 | Built: the path with and without the skip, what the game's Start does (session, seed, packet), co-op risks, tests |
| Adding new castle maps | [new_maps.md](new_maps.md) | 2026-12-25 | It is possible: how chapters load, the existing level editor, what our mod must change, order of work |
| HoD Tools, the existing level editor and mod loader | [hod_tools.md](hod_tools.md) | 2026-12-25 | Features, what it touches when run, which map features need its extra DLL, common mistakes |
| Sorin's kit: what he has, what is missing, ideas to finish it | [sorin_kit.md](sorin_kit.md) | 2026-12-25 | Gaps against the cast, ideas with effort and risk, an order to build them. Numbers are proposals for Dennis |
| Sorin's attack effects: what anime and pixel sword effects have in common, how his are drawn | [sorin_attack_effects.md](sorin_attack_effects.md) | 2026-12-26 | Style rules with links, the picture pack, how to make another effect |
| Skill levels, equipment and skill pages, item caps, soul odds, dual crush selection | [engine_notes.md](engine_notes.md) | 2026-12-20 to 12-26 | Function addresses and formulas read from the recompiled code |
| What the game's skills gain at level 5 and 9 (more knives, more kunai) | [skill_levels_5_and_9.md](skill_levels_5_and_9.md) | 2026-12-27 | Which skills change and where, how a shot knows its level |
| Hidden effects of armor and accessories, damage and defense, status effects, how enemy drops are rolled | [hidden_passives.md](hidden_passives.md) | 2026-12-27 | What every effect number does, what stacks, formulas, what is still unknown. The in-game database is built on it |
| Command specials of weapons: which weapon has which, who can do it, where the numbers are | [weapon_specials.md](weapon_specials.md) | 2026-12-27 | Record layout of `weaponskillset.dat`, the field in the weapon table, each character's list |
| Enemies and shots that run faster above 60 FPS | [fps_enemy_logic.md](fps_enemy_logic.md) | 2026-12-26 | What was wrong with Ectoplasm and Frozen Shade, numbers before and after, how the game keeps time, how to find the next ones, which hook fits which code |
| Nathan Graves from Circle of the Moon: whip, movement, the two-card system, what players liked and disliked | [nathan_graves.md](nathan_graves.md) | 2026-12-28 | Lessons for a new whip character. Web sources only, mostly fan guides |

Older references: [../HOD_MECHANICS_AND_TECH.md](../HOD_MECHANICS_AND_TECH.md) (mechanics, movement tech, luck) and [../../MODDING_CONTEXT.md](../../MODDING_CONTEXT.md) (file formats).

## Reports in the private data repo

This repo is public and never holds game data or anything derived from it. Research that quotes the game's tables is in
[TinkerMans/hod-vanilla-data-reference](https://github.com/TinkerMans/hod-vanilla-data-reference) (private; ask TinkerMans for access):

| Topic | Where |
| --- | --- |
| Balancing Hard+ and Legend gear: recommendations, weapon and skill math, armor, drop odds | `research/gear_balance/` |
| Every weapon and skill measured in the game (hits, casting time, MP), and all characters compared over whole fights | `research/attack_study/` |
| Where every character's martial arts, spells, glyphs, subweapons and souls drop, with odds | `skill_locations.md` |
| Vanilla tables: items, enemies, chests, loot per character, one page per chapter | `README.md` |

## Adding research

1. **Pick the repo.** Item, enemy or drop tables, odds worked out from them, and bot balance output go in the private repo under `research/`.
   Code findings, designs and web research go here. If a report has both, put the report there and only its table-free findings here.
2. **One file per topic** (a folder when it has background notes). Update an existing report instead of starting a second one.
3. **Say how sure you are.** Start with the date, the commit or version, and what was measured in the game, read in the code, calculated or guessed. Link web sources.
4. **Leave out** personal details, private chat, local paths and credentials.
5. **Add a row** to the table above, in the same pull request as the report. For a private report, list its topic and path only.
6. **When work makes a report outdated,** add a status line at its top instead of rewriting its history.
