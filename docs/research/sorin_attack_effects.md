# How Sorin's attack effects are drawn, and why they look like this

2026-12-26, for v3.2.15. Web research for style only; the art is original. The timing and size facts are read from the code.

## What anime and pixel sword effects have in common

| Idea | Where it is used |
| --- | --- |
| A glint before the cut, then one or two all-white frames when it lands | `flash` in `DrawPiece`: white on black ink for 0.034 s |
| Black ink behind the colour, like a brush stroke | the darkest of the six shades is always black, for every sword |
| Cuts that hang as threads of light, then open | distant cut (three threads, then one stroke) and dash cut (one line that opens when he sheathes) |
| Tapered crescents: thick in the middle, pointed at both ends, bright outer edge | flying edge, distant cut, counter |
| The full shape shows for only a moment, then the tail breaks up first | `gone` and `Break` |

Three parallel cuts read as claw marks. That was the problem with the old dash cut, so no effect of his should use them.

Sources: [Demon Slayer visual grammar](https://jbsiraudin.github.io/blog/demon-slayer-visual-grammar),
[slash effect tutorials by Jason Tom Lee](https://jasontomlee.itch.io), [Pixelblog 9 by Slynyrd](https://www.slynyrd.com/).

## How it works

- `tools/sorin_art/fx/*.png` are PixelLab pictures at their size in the game, in six shades. `tools/build_sorin_fx.py` packs them into `mod_assets/sorin_fx.bin`.
- `sorin_fx_art.h` loads the pack. A pixel keeps only its shade; the sword's colours (`kLooks`) are put in when it is drawn, so one picture serves every sword.
- `sorin_moves_fx.h` places each picture on its damage box and scales it to the box. Boxes, beats and reach were not changed.
- A teammate's effects are drawn at 60%.
- The counter's answer is sent as pose 138 (`kCounterCut`), so friends see its own effect.

## Making another one

PixelLab's `/generate-image-v2` with a six-shade `target_palette`, asked for at the exact size in the game, gave clean results. Its `/vfx` effects were weaker.
Pictures of thin blades look jagged when turned, so the orbiting blades are drawn as shapes instead.
