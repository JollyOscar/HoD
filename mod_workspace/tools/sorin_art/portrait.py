"""Sorin's portrait: an original illustration written as SVG (no game art, no traced art).

  python portrait.py out.svg      then render at 704x896 with any browser (transparent background):
  chrome --headless --screenshot=portrait.png --window-size=704,896 --default-background-color=00000000 out.svg
The rendered picture is kept beside this file as portrait.png and read by build_sorin_menu.py, which expects
the face around (366, 200). Hard-edged shading: a base tone, clipped shadows, clipped lights, an ink line.
"""
from __future__ import annotations

import math
import sys

INK = "#0a0c10"
COAT, COAT_S, COAT_D, COAT_L = "#1f4a3f", "#143129", "#0c1d1a", "#3a7460"
LIN, LIN_S = "#6a2434", "#3c121d"
GOLD, GOLD_S, GOLD_L = "#b98a42", "#6b4a1f", "#f3dda0"
LEATHER, LEATHER_S, LEATHER_L = "#6b3520", "#3b1b10", "#a4603a"
DARK, DARK_S, DARK_L = "#2b2834", "#17151d", "#57526a"
SKIN, SKIN_S, SKIN_D, SKIN_L = "#efc9a4", "#c98f6d", "#9a5f48", "#ffe6cb"
HAIR, HAIR_S, HAIR_D, HAIR_L = "#c4622c", "#8a3a1a", "#54200f", "#f0a05a"
STEEL, STEEL_S, STEEL_L = "#aab4b8", "#5b666c", "#f2f7f6"

out: list[str] = []
E = out.append
_n = 0


def part(d: str, base: str, shade=(), line: float = 4.0, ink: str = INK):
    """A closed shape with shading kept inside it. shade = [(path, colour) or (path, colour, stroke width)]."""
    global _n
    _n += 1
    E(f'<clipPath id="c{_n}"><path d="{d}"/></clipPath><path d="{d}" fill="{base}"/><g clip-path="url(#c{_n})">')
    for s in shade:
        if len(s) == 2:
            E(f'<path d="{s[0]}" fill="{s[1]}"/>')
        else:
            E(f'<path d="{s[0]}" fill="none" stroke="{s[1]}" stroke-width="{s[2]}" stroke-linecap="round" stroke-linejoin="round"/>')
    E("</g>")
    if line:
        E(f'<path d="{d}" fill="none" stroke="{ink}" stroke-width="{line}" stroke-linejoin="round"/>')


def ink(d: str, w: float = 3.0, col: str = INK):
    E(f'<path d="{d}" fill="none" stroke="{col}" stroke-width="{w}" stroke-linecap="round" stroke-linejoin="round"/>')


def trim(d: str, w: float = 7.0):
    ink(d, w + 5)
    ink(d, w, GOLD)
    ink(d, w * 0.36, GOLD_L)


def belt(x0, y0, x1, y1, w=20.0, buckle: float | None = 0.5, sag=0.0, holes=True):
    """A strap from one edge to another with stitching, holes and a square buckle at `buckle` (0..1)."""
    dx, dy = x1 - x0, y1 - y0
    n = math.hypot(dx, dy)
    ux, uy = dx / n, dy / n
    px, py = -uy * w / 2, ux * w / 2
    mx, my = (x0 + x1) / 2 - uy * sag * 2, (y0 + y1) / 2 + ux * sag * 2
    d = (f"M{x0 - px:.1f} {y0 - py:.1f}Q{mx - px:.1f} {my - py:.1f} {x1 - px:.1f} {y1 - py:.1f}"
         f"L{x1 + px:.1f} {y1 + py:.1f}Q{mx + px:.1f} {my + py:.1f} {x0 + px:.1f} {y0 + py:.1f}Z")
    low = f"M{x0 + px * 0.55:.1f} {y0 + py * 0.55:.1f}Q{mx + px * 0.55:.1f} {my + py * 0.55:.1f} {x1 + px * 0.55:.1f} {y1 + py * 0.55:.1f}"
    top = f"M{x0 - px * 0.5:.1f} {y0 - py * 0.5:.1f}Q{mx - px * 0.5:.1f} {my - py * 0.5:.1f} {x1 - px * 0.5:.1f} {y1 - py * 0.5:.1f}"
    part(d, LEATHER, [(low, LEATHER_S, w * 0.5), (top, LEATHER_L, 2.4)], 3.4)

    def on(t):
        return ((1 - t) ** 2 * x0 + 2 * t * (1 - t) * mx + t * t * x1, (1 - t) ** 2 * y0 + 2 * t * (1 - t) * my + t * t * y1)
    if buckle is None:
        return
    bx, by = on(buckle)
    if holes:
        for k in (1.7, 2.5, 3.3):
            hx, hy = bx + ux * w * k * 0.62, by + uy * w * k * 0.62
            if (hx - x0) * ux + (hy - y0) * uy > n - w * 0.4:
                continue
            E(f'<circle cx="{hx:.1f}" cy="{hy:.1f}" r="{w * 0.09:.1f}" fill="{INK}"/>')
    h = w * 0.72
    E(f'<g transform="translate({bx:.1f} {by:.1f}) rotate({math.degrees(math.atan2(dy, dx)):.1f})">'
      f'<rect x="{-h * 0.72:.1f}" y="{-h:.1f}" width="{h * 1.44:.1f}" height="{h * 2:.1f}" rx="3" fill="none" stroke="{INK}" stroke-width="{w * 0.42:.1f}"/>'
      f'<rect x="{-h * 0.72:.1f}" y="{-h:.1f}" width="{h * 1.44:.1f}" height="{h * 2:.1f}" rx="3" fill="none" stroke="{GOLD}" stroke-width="{w * 0.24:.1f}"/>'
      f'<path d="M{-h * 0.72:.1f} {-h:.1f}h{h * 1.44:.1f}" stroke="{GOLD_L}" stroke-width="{w * 0.13:.1f}"/>'
      f'<path d="M{-h * 0.7:.1f} 0h{h * 1.3:.1f}" stroke="{GOLD_L}" stroke-width="{w * 0.15:.1f}"/></g>')


def spike(rx, ry, tx, ty, w, bend=0.0, tone=0):
    """One hard lock of hair from its root to its tip; bend pushes the middle sideways."""
    dx, dy = tx - rx, ty - ry
    n = math.hypot(dx, dy)
    ux, uy = dx / n, dy / n
    px, py = -uy, ux
    if px * 0.6 + py < 0:                                # p = the side away from the light
        px, py, bend = -px, -py, -bend
    ax, ay = rx - px * w, ry - py * w
    bx, by = rx + px * w, ry + py * w
    cx, cy = rx + dx * 0.55 + px * bend, ry + dy * 0.55 + py * bend
    d = (f"M{ax:.1f} {ay:.1f}Q{cx - px * w * 0.72:.1f} {cy - py * w * 0.72:.1f} {tx:.1f} {ty:.1f}"
         f"Q{cx + px * w * 0.62:.1f} {cy + py * w * 0.62:.1f} {bx:.1f} {by:.1f}Z")
    dark = (f"M{rx + px * w * 0.1:.1f} {ry + py * w * 0.1:.1f}Q{cx + px * w * 0.12:.1f} {cy + py * w * 0.12:.1f} {tx:.1f} {ty:.1f}"
            f"L{bx + px * 40:.1f} {by + py * 40:.1f}Z")
    lit = f"M{rx - px * w * 0.55 + dx * 0.12:.1f} {ry - py * w * 0.55 + dy * 0.12:.1f}Q{cx - px * w * 0.42:.1f} {cy - py * w * 0.42:.1f} {tx - dx * 0.2:.1f} {ty - dy * 0.2:.1f}"
    base, shade, light = ((HAIR, HAIR_S, HAIR_L), (HAIR_S, HAIR_D, HAIR))[tone]
    part(d, base, [(dark, shade), (lit, light, max(2.0, w * 0.17))], 3.6)


def glove(x, y, rot, s=1.0, flip=1):
    """A closed fist round a shaft that runs left to right through it."""
    E(f'<g transform="translate({x} {y}) rotate({rot}) scale({s * flip} {s})">')
    part("M-40 -20Q-34 -40 -4 -42L30 -38Q46 -30 46 -8L42 26Q34 42 4 42L-26 38Q-44 24 -40 -20Z", DARK,
         [("M-50 14Q0 30 60 6L60 60L-50 60Z", DARK_S)], 4)
    for k in range(4):
        xx = -32 + k * 19
        part(f"M{xx} -40Q{xx + 11} -50 {xx + 19} -38L{xx + 19} -8Q{xx + 10} 2 {xx} -8Z", DARK,
             [(f"M{xx + 11} -50L{xx + 30} -50L{xx + 30} 4L{xx + 11} 4Z", DARK_S), (f"M{xx + 5} -34L{xx + 5} -16", DARK_L, 3)], 3)
    part("M-44 -6Q-30 -16 -6 -8L18 2Q24 14 10 18Q-14 18 -40 10Z", DARK, [("M-44 8Q-10 22 24 12L24 30L-44 30Z", DARK_S), ("M-32 -4Q-14 -8 4 2", DARK_L, 3)], 3)
    E("</g>")


def picture() -> str:
    E('<svg xmlns="http://www.w3.org/2000/svg" width="704" height="896" viewBox="0 0 704 896"><defs>'
      '<linearGradient id="fade" x1="0" y1="0" x2="0" y2="1"><stop offset=".88" stop-color="#fff"/><stop offset=".99" stop-color="#000"/></linearGradient>'
      '<mask id="bottom"><rect width="704" height="896" fill="url(#fade)"/></mask></defs><g mask="url(#bottom)" stroke-miterlimit="3">')

    # ---- coat, back half and lining, falling straight
    part("M250 590L486 590L520 900L214 900Z", LIN, [("M250 590L486 590L500 700L236 700Z", LIN_S), ("M300 640L286 900M436 640L452 900", LIN_S, 16)])
    # legs
    part("M282 600L460 600L470 900L384 900L372 700L360 900L268 900Z", DARK,
         [("M372 640L390 900L350 900Z", DARK_S), ("M282 600L300 600L300 900L262 900Z", DARK_S), ("M330 680L322 900M428 680L436 900", DARK_L, 5)])
    belt(268, 806, 362, 792, 20, 0.45)
    belt(380, 790, 470, 806, 20, 0.6)

    # ---- body: open black shirt over the chest, fitted vest
    part("M286 330L450 330L462 616L278 616Z", DARK,
         [("M286 330L322 330L306 616L270 616Z", DARK_S), ("M450 330L424 330L440 616L470 616Z", DARK_S), ("M368 430L368 616", DARK_S, 8),
          ("M334 440Q328 520 332 600M404 440Q410 520 406 600", DARK_L, 4)])
    # neck and open collar
    part("M326 262L322 334Q344 372 368 408Q392 372 414 334L410 262Z", SKIN,
         [("M320 280Q366 336 416 280L418 330Q392 330 368 346Q344 330 318 336Z", SKIN_S), ("M326 330Q350 352 366 402M412 330Q388 352 370 402", SKIN_D, 3),
          ("M352 300Q352 326 362 342M390 300Q388 326 376 342", SKIN_D, 3)])
    part("M322 318L286 340L344 432L368 408Q340 366 322 334Z", DARK_S, [("M300 344L346 420", DARK_L, 4)])
    part("M414 318L450 340L392 432L368 408Q396 366 414 334Z", DARK_S, [("M436 344L390 420", DARK_L, 3)])

    # ---- belts: two across the chest, two at the waist
    belt(270, 392, 474, 520, 22, 0.40)
    belt(262, 446, 474, 574, 22, 0.70)
    belt(262, 590, 480, 590, 26, 0.34, 5)
    belt(258, 612, 484, 632, 22, 0.66, 6)
    ink("M330 640L322 720", 14)
    ink("M330 640L322 720", 9, LEATHER)                                # loose belt end

    # ---- coat front panels: long straight edges
    for m in (1, -1):
        g = "" if m == 1 else ' transform="translate(736 0) scale(-1 1)"'
        E(f"<g{g}>")
        part("M322 322Q236 330 178 366Q160 420 172 520L186 640L160 900L292 900L298 640Q300 480 288 400Z", COAT,
             [("M178 366L214 372Q214 520 222 640L206 900L150 900L186 640L160 500Z", COAT_S if m == 1 else COAT_D), ("M262 420Q250 560 262 660L248 900", COAT_S, 14),
              ("M286 400Q296 520 290 640L284 900L300 900L306 400Z", COAT_D), ("M240 392Q230 520 238 640L226 900", COAT_L if m == 1 else COAT, 5)])
        trim("M322 324Q284 372 292 470L298 640L292 900", 7)
        E("</g>")
    # lapels
    part("M318 322L262 352L236 430L276 452L262 486L296 560Q296 440 322 372Z", COAT, [("M318 322L300 380Q286 460 292 560L310 560L340 330Z", COAT_S), ("M262 366L246 426L282 450", COAT_L, 4)])
    part("M418 322L474 352L500 430L460 452L474 486L440 560Q440 440 414 372Z", COAT_S, [("M474 352L500 430L460 452L474 486L440 560L520 560L520 340Z", COAT_D), ("M470 366L488 424", COAT_L, 3)])
    ink("M262 352L236 430L276 452L262 486L296 560", 3.4, GOLD)
    ink("M474 352L500 430L460 452L474 486L440 560", 3.4, GOLD)

    # ---- far arm (right side of the picture), forearm across to the sword
    part("M470 340Q554 350 580 408Q600 480 590 560Q584 610 560 640L478 664L462 606L510 580Q512 500 498 440Z", COAT_S,
         [("M580 408Q600 480 590 560Q584 610 560 640L478 664L472 640L540 612Q560 520 548 420Z", COAT_D), ("M520 380Q540 460 534 560", COAT, 12), ("M508 372Q524 440 520 540", COAT_L, 4)])
    belt(504, 452, 592, 440, 20, 0.42)
    belt(510, 492, 598, 484, 20, 0.62)

    # ---- sword held in its sheath, guard up
    E('<g transform="translate(448 640) rotate(-52)">')
    part("M-330 -13L28 -15L28 15L-330 13Q-344 0 -330 -13Z", LIN, [("M-340 2L40 2L40 20L-340 20Z", LIN_S), ("M-320 -7L24 -8", "#c2566c", 4)])
    for x in (-330, -150, -8):
        part(f"M{x} -17h22v34h-22z", GOLD, [(f"M{x} 2h22v20h-22z", GOLD_S), (f"M{x + 3} -11h16", GOLD_L, 4)], 3.4)
    part("M28 -9L44 -9L44 9L28 9Z", STEEL, [("M28 1L44 1L44 12L28 12Z", STEEL_S), ("M28 -5L44 -5", STEEL_L, 3)], 3)
    part("M44 -36Q60 -24 54 0Q60 24 44 36Q66 34 70 0Q66 -34 44 -36Z", GOLD, [("M44 4L80 4L80 40L44 40Z", GOLD_S), ("M56 -26Q64 -12 62 0", GOLD_L, 3)], 3.6)
    part("M68 -10L196 -12L196 12L68 10Z", DARK_S, [("M68 2L196 2L196 14L68 14Z", INK)])
    for i in range(8):
        x = 74 + i * 15
        part(f"M{x} 0l7.5 -8l7.5 8l-7.5 8z", LEATHER_L, [(f"M{x} 1h16v10h-16z", LEATHER)], 2.4)
    part("M194 -14Q216 -14 216 0Q216 14 194 14Z", GOLD, [("M194 3h26v14h-26z", GOLD_S), ("M198 -8Q208 -8 211 -3", GOLD_L, 3)], 3.6)
    E("</g>")
    part("M560 640L478 664L448 640L454 590L510 578L540 600Z", COAT_S, [("M560 640L478 664L452 646L520 622Z", COAT_D)])
    trim("M474 584Q452 620 470 664", 7)
    glove(440, 646, -52, 1.0)

    # ---- near arm (left side), hanging straight, belts on the sleeve
    part("M262 338Q176 346 152 412Q130 500 128 600L120 760L216 764L228 610Q236 500 244 430Z", COAT,
         [("M262 338L244 430Q236 500 228 610L216 764L184 764L198 600Q200 480 226 380Z", COAT_S), ("M170 430Q152 520 152 610L146 750", COAT_L, 8), ("M206 420Q184 520 182 640L174 756", COAT_S, 8)])
    belt(136, 500, 240, 508, 22, 0.36)
    belt(130, 544, 236, 554, 22, 0.62)
    belt(122, 700, 220, 704, 20, 0.42)
    trim("M119 744L217 748", 9)
    part("M126 756L212 758L216 830Q200 880 164 876Q126 864 124 820Z", DARK, [("M176 756L216 756L216 890L150 890Z", DARK_S), ("M142 780L142 836M162 790L162 850", DARK_L, 4)])
    # squared shoulder plates
    part("M306 326Q210 324 156 374L138 446Q190 424 250 436L300 380Z", COAT, [("M138 446Q190 424 250 436L300 380L306 350Q240 392 146 414Z", COAT_S), ("M290 334Q214 336 170 378", COAT_L, 6)])
    trim("M140 444Q192 422 250 436", 6)
    part("M430 326Q526 324 580 374L598 446Q546 424 486 436L436 380Z", COAT_S, [("M598 446Q546 424 486 436L436 380L430 356Q500 392 592 414Z", COAT_D), ("M452 336Q520 338 562 374", COAT_L, 4)])
    trim("M596 444Q544 422 486 436", 6)

    # ---- hair behind the head
    for a in ((304, 196, 262, 226, 16, -6), (304, 172, 238, 172, 19, 8), (434, 196, 486, 226, 16, 6), (432, 172, 510, 192, 19, -8)):
        spike(*a, tone=1)
    # high collar, inside then outside
    part("M306 262Q276 250 252 214Q240 270 262 318L320 352L330 300Z", LIN_S, [("M258 230Q256 280 276 318", LIN, 10)])
    part("M428 262Q458 250 482 214Q494 270 472 318L414 352L404 300Z", LIN_S, [("M476 230Q478 280 460 318", LIN, 8)])
    part("M252 214Q236 280 250 330L318 372L326 336L272 304Q254 262 252 214Z", COAT, [("M262 300L322 340L318 380L240 340Z", COAT_S)])
    part("M482 214Q498 280 484 330L416 372L408 336L462 304Q480 262 482 214Z", COAT_S, [("M472 300L412 340L416 380L494 340Z", COAT_D)])
    trim("M252 214Q254 262 272 304L326 336", 4.5)
    trim("M482 214Q480 262 462 304L408 336", 4.5)

    # ---- head: ears, face with a hard jaw
    part("M308 188Q292 180 294 204Q298 230 312 234Z", SKIN_S, [("M300 196Q302 214 310 224", SKIN_D, 3)], 3.4)
    part("M426 188Q442 180 440 204Q436 230 422 234Z", SKIN_S, [("M434 196Q432 214 424 224", SKIN_D, 3)], 3.4)
    part("M306 140Q302 190 310 228L322 262L346 290Q366 298 388 290L412 262L424 228Q432 190 428 140Q366 100 306 140Z", SKIN,
         [("M428 130L400 176Q406 226 392 258L372 296L440 300Z", SKIN_S), ("M300 120L440 120L432 166Q402 158 386 172Q366 158 344 170Q322 158 304 172Z", SKIN_S),
          ("M322 236L336 262L350 278L330 280L308 240Z", SKIN_S), ("M346 276Q366 284 388 275L384 300L350 300Z", SKIN_S), ("M326 224Q334 230 344 226", SKIN_L, 6)], 3.8)
    # brows: low and level, drawn together
    part("M318 186L350 193L358 199L350 201L320 194Z", HAIR_D, [], 1.5)
    part("M416 186L384 193L376 199L384 201L414 194Z", HAIR_D, [], 1.5)
    # eyes
    for m in (1, -1):
        g = "" if m == 1 else ' transform="translate(734 0) scale(-1 1)"'
        E(f"<g{g}>")
        part("M322 206L338 202L356 211L348 217L330 216Z", "#e9e4da", [("M320 200L360 206L358 211L320 207Z", "#a39a92")], 0)
        E('<path d="M333 203h15v14q-7 3 -13 0z" fill="#3f8a68"/><path d="M333 203h15v6h-15z" fill="#1b4434"/><circle cx="341" cy="210" r="2.6" fill="#07100c"/>'
          f'<circle cx="{338 if m == 1 else 344}" cy="207" r="1.8" fill="#fff"/>')
        ink("M318 208L324 204L339 200.5L357 211", 4.6)
        ink("M330 217.5L349 218", 2.0, SKIN_D)
        ink("M326 197L352 203", 1.8, SKIN_D)
        E("</g>")
    ink("M362 198L357 238L362 243L374 243", 2.8, SKIN_D)
    part("M366 206L372 240L366 243L380 240L376 206Z", SKIN_S, [], 0)
    ink("M346 262Q358 259 366 261Q378 259 390 263", 3.6, "#5b2a20")
    ink("M356 270L378 270", 2.6, SKIN_D)
    ink("M396 212L388 250", 3.0, "#b4674e")                              # old duelling scar

    # ---- hair: thrown up and back over one side from a sharp hairline, long on top and short at the temples
    for a in ((316, 150, 258, 120, 19, 10), (424, 150, 502, 150, 19, -12), (324, 130, 262, 72, 23, 14), (420, 132, 536, 98, 24, -20)):
        spike(*a, tone=1)
    part("M300 178Q292 118 330 92Q368 70 408 90Q440 112 434 178L426 158L414 148L402 134L384 142L370 126L350 142L336 132L322 150L310 158Z", HAIR_S,
         [("M300 178Q292 118 330 92L336 134L310 162Z", HAIR_D), ("M434 178Q440 112 408 90L396 132L426 162Z", HAIR_D)], 3.6)
    for a in ((412, 122, 524, 48, 27, -24), (336, 116, 288, 34, 26, 18), (396, 112, 482, 14, 29, -22), (356, 110, 336, 12, 28, 14), (376, 110, 414, 6, 29, -10)):
        spike(*a)
    for a in ((416, 146, 484, 118, 13, -10), (322, 146, 286, 98, 13, 8), (402, 138, 462, 78, 16, -14), (338, 136, 316, 64, 16, 10), (382, 134, 424, 52, 17, -12), (358, 134, 366, 50, 17, 4)):
        spike(*a)
    # loose strands over the brow
    spike(346, 126, 322, 198, 9, -12)
    spike(358, 126, 350, 186, 6, -5)
    spike(384, 126, 404, 180, 7, 8)
    # sideburns
    spike(308, 160, 316, 232, 7, -3, 1)
    spike(426, 160, 418, 228, 7, 3, 1)
    E("</g></svg>")
    return "\n".join(out)


if __name__ == "__main__":
    open(sys.argv[1], "w", encoding="utf8").write(picture())
