"""Rafe's art, without the game: every picture a move names exists, every base animation is covered, his own numbers stay put.
Run: python mod_workspace/tools/tests/rafe_art_test.py"""
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from rafe_art import poses  # noqa: E402

try:
    import build_rafe_art as art  # needs numpy and PIL, which GitHub's check doesn't have
except ModuleNotFoundError:
    art = None

ART, SWING_TICKS = Path(poses.__file__).parent, 35
places, whip_places = (json.loads((ART / f"{n}.json").read_text()) for n in ("pics", "whip"))
lines = [*poses.BASE.values(), *(line for _, _, line in poses.MOVES)]
missing = {p for line in lines for p, _ in line} - set(places["pics"])
assert not missing, sorted(missing)
assert sorted(poses.BASE) == list(range(83))
assert [m[0] for m in poses.MOVES] == ["whip_run", "card", "card_low", "card_air", "rush", "rush_ice", "tower", "moon_in", "moon", "moon_out",
                                       "hurt", "hurt_back", "blown", "dead", "crush", "taunt"], "the game code plays them by number: only append"
assert all(t > 0 for line in lines for _, t in line)
for n in (34, 36, 38, 66):
    assert sum(t for _, t in poses.BASE[n]) == SWING_TICKS, n     # body and whip stay in step
assert sum(t for _, t in poses.MOVES[0][2]) == SWING_TICKS
assert len(whip_places["forward"]) == len(whip_places["down"]) == SWING_TICKS
if art is None:
    print("rafe_art_test: ok (the pictures themselves not checked: no numpy / PIL here)")
    sys.exit(0)
pics, whip = art.Pictures(), art.Pictures("whip")
assert art.SWING_TICKS == SWING_TICKS and pics.sheet.max() <= 15 and whip.sheet.max() <= 7
assert set(art.WHIPS.values()) == set(whip_places["looks"])
for book, spots in ((pics, list(places["pics"].values())), (whip, whip_places["forward"] + whip_places["down"])):
    assert all(book.board(spot).any() for spot in spots)
assert len({tuple(art.outfit(pics.palette, i)) for i in range(8)}) == 8
print("rafe_art_test: ok")
