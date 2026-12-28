"""Rafe's art, without the game: every picture a move names exists, every base animation is covered, his own numbers stay put.
Run: python mod_workspace/tools/tests/rafe_art_test.py"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import build_rafe_art as art  # noqa: E402
from rafe_art import poses  # noqa: E402

pics, whip = art.Pictures(), art.Pictures("whip")
lines = [*poses.BASE.values(), *(line for _, _, line in poses.MOVES)]
missing = {p for line in lines for p, _ in line} - set(pics.places["pics"])
assert not missing, sorted(missing)
assert sorted(poses.BASE) == list(range(83))
assert [m[0] for m in poses.MOVES] == ["whip_run", "card", "card_low", "card_air", "rush", "rush_ice", "tower", "moon_in", "moon", "moon_out",
                                       "hurt", "hurt_back", "blown", "dead", "crush", "taunt"], "the game code plays them by number: only append"
assert all(t > 0 for line in lines for _, t in line)
assert pics.sheet.max() <= 15 and whip.sheet.max() <= 7
for n in (34, 36, 38, 66):
    assert sum(t for _, t in poses.BASE[n]) == art.SWING_TICKS, n     # body and whip stay in step
assert sum(t for _, t in poses.MOVES[0][2]) == art.SWING_TICKS
assert len(whip.places["forward"]) == len(whip.places["down"]) == art.SWING_TICKS
assert set(art.WHIPS.values()) == set(whip.places["looks"])
for place in (*pics.places["pics"].values(), *whip.places["forward"], *whip.places["down"]):
    assert art.Pictures.board(whip if place in whip.places["forward"] + whip.places["down"] else pics, place).any()
assert len({tuple(art.outfit(pics.palette, i)) for i in range(8)}) == 8
print("rafe_art_test: ok")
