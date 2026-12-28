# Draft release notes: v3.3.5

**This is a draft, not a release.** Everything below has its line in the `changelog` of `mod_config.json` (the in-game F9 notes).
`PATCH_NOTES.md` is written from published releases by `tools/gen_patch_notes.py`.
v3.3.4 is the live release; this lists what comes on top of it: #219 and #221.

## New

- 26 more +1 items, each from chests that give the normal version on Hard.
  - Hard+ only, not on Legend: Crimson Cloak, Valkyrie Mail, Mask and Greaves, Daybreak, Dainslef, Ascalon, Viking Helmet, Brilliant Mail, Rosary, Moon Brooch, Arachne Hennin, Succubus Boots, Gambler Glasses, Power Belt and Feather Boots.
  - Legend only: Healing Mail, Heavy Armor, Dragon Helm, Shogun Helmet, Benten Raiment, Balmung, Alucard Shield, Tear Of Blood, Diamond Brooch and Princess Tiara.

## Balance

- Nine +1 items drop on Legend only now, no longer on Hard+: Dracula's Tunic, Robe Decollete, Europa's Dress, Witch's Hat, Midnight Tiara, Simon's Cloak, Minerva Greaves, Artemis Shoes and Vorpal Blade. The Tunic, the Robe, the Hat, the Tiara and the Greaves got stronger.
- Legend-only gear that was only as strong as Hard+ gear got stronger too: the Samurai set, Demon's Mail, Fuma's set, Retro Helm, Boots and Cloak, Longinus +1 (ATK 96), Claimh Solais +2 (ATK 140) and Yasutsuna +2 (ATK 76).

## Known issues

- None of this has been played over real internet.
- The names and descriptions of the mod's own items are English in every language.
- Some older items are rarer in the chests that got new ones, for example Soul Steal in the Ch11 Legend purple chest (2.8% to 1.9%). Normal and Hard are unchanged, and no vanilla item is rarer than on Hard.

## At the release

- The netplay build tag is `2.04-ExMod3.3.5`: friends on an older version can't join.
- #221: a chest's drops may add up to more than 1000 over all characters; the limit counts per character, as the game rolls. It fixes the data build and changes no drop chance.
- The exe is new too (#219 gives the new weapons their base weapon's moves): build it before the data build with `--exe`.

Check on the release build before publishing: `verify_mod.py`, and the start of the exact build that gets published.
