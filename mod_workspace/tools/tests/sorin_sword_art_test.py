"""Each of Sorin's own swords has its own icon and its own blade, and the exe's icons are the ones drawn in sword_art.py.

  python mod_workspace/tools/tests/sorin_sword_art_test.py      no game files needed
"""
import re
import struct
import sys
from pathlib import Path

WORKSPACE = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(WORKSPACE), str(WORKSPACE / "tools"), str(WORKSPACE / "tools" / "sorin_art")]

import sword_art  # noqa: E402
from patchers import sorin_gear as gear  # noqa: E402

SRC = WORKSPACE / "recomp_build/pkg/src/src"


def main() -> None:
    swords, specs = sword_art.SWORDS, gear.SORIN_WEAPONS
    assert [s.name for s in swords] == [w["name"] for w in specs]
    assert sword_art.HEADER.read_text(encoding="utf-8") == sword_art.header(), "run tools/sorin_art/sword_art.py: the exe's icons are out of date"
    assert len({tuple(sword_art.rgba(s)) for s in swords}) == len(swords), "two swords share an icon"
    blades = {repr(sorted((p, s.pal[c]) for p, c in s.held(26).items())) for s in (*swords, sword_art.STEEL, sword_art.MACE)}
    assert len(blades) == len(swords) + 2, "two swords share a blade"

    # the record names the picture file and the icon drawn for that sword
    files = {byte: (look, art) for byte, look, art in sword_art.files()}
    assert len(files) == len(sword_art.files()) and 0xC0 not in files
    own_look = re.search(r"kFirstBluntId \? 0u : kIronLook", (SRC / "sorin_gear_core.h").read_text(encoding="utf-8"))
    assert own_look, "OwnLook changed: check LOOK in sword_art.py"
    base = bytearray(150)
    struct.pack_into(">H", base, 10, 1)  # a slashing weapon
    for n, spec in enumerate(specs):
        rec = gear.build_weapon(bytes(base), spec, 0)
        look, art = files[rec[gear.GFX_OFF + 4 * (gear.SORIN_ID - 1) + 3]]
        assert art is swords[n], spec["name"]
        i = spec["id"] - 165
        assert look == (i if i < 15 else 10 + (i - 10) % 5 if i < 25 else 0 if i == 25 else 15), spec["name"]
        assert struct.unpack_from(">H", rec, gear.ICON_OFF)[0] == sword_art.FIRST_CELL + n

    # stars: an upgrade never has fewer than its base, 5 only for his two families
    stars = {w["name"]: w["rarity"] for w in specs}
    for name, r in stars.items():
        assert r >= stars[name.split(" +")[0]], name
        assert (r == 5) == name.startswith(("Valcrest Unbowed", "Starless Meridian")), name
    print("all checks passed")


if __name__ == "__main__":
    main()
