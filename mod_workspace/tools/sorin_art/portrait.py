"""Sorin's portrait: an original illustration written as SVG (no game art, no traced art).

  python portrait.py out.svg      then render at 704x896 with any browser (transparent background);
The rendered picture is kept beside this file as portrait.png and read by build_sorin_menu.py.
"""
from __future__ import annotations

import math
import random
import sys

R = random.Random(12)
out: list[str] = []
E = out.append


def path(d, fill="none", **kw):
    a = " ".join(f'{k.replace("_", "-")}="{v}"' for k, v in kw.items())
    E(f'<path d="{d}" fill="{fill}" {a}/>')


def strands(roots, tips, n, cols, w=(1.0, 3.4), bend=26, op=(0.45, 0.95)):
    """Hair: tapered locks between a root curve and a tip curve (each three points)."""
    def on(c, t):
        (x0, y0), (x1, y1), (x2, y2) = c
        return ((1 - t) ** 2 * x0 + 2 * t * (1 - t) * x1 + t * t * x2, (1 - t) ** 2 * y0 + 2 * t * (1 - t) * y1 + t * t * y2)
    for i in range(n):
        t = R.random()
        a, b = on(roots, t), on(tips, min(1, max(0, t + R.uniform(-0.1, 0.1))))
        mx, my = (a[0] + b[0]) / 2 + R.uniform(-bend, bend) * 0.4 + bend * 0.5, (a[1] + b[1]) / 2 + R.uniform(-8, 8)
        ww = R.uniform(*w)
        path(f"M{a[0]:.1f} {a[1]:.1f}Q{mx - ww:.1f} {my:.1f} {b[0]:.1f} {b[1]:.1f}Q{mx + ww:.1f} {my:.1f} {a[0] + ww:.1f} {a[1]:.1f}Z",
             R.choice(cols), opacity=f"{R.uniform(*op):.2f}")


def folds(lines, col, w, op, blur="soft2"):
    for d in lines:
        path(d, stroke=col, stroke_width=w, opacity=op, stroke_linecap="round", filter=f"url(#{blur})")


def trim(d, w=7):
    path(d, stroke="#4a3216", stroke_width=w + 3, stroke_linejoin="round")
    path(d, stroke="#a8803e", stroke_width=w, stroke_linejoin="round")
    path(d, stroke="#ecd49a", stroke_width=w * 0.36, stroke_linejoin="round", opacity="0.9")


HAIR = ["#7a3018", "#93401f", "#a94f27", "#c26833", "#d98a4e", "#5a2212"]
HAIR_D = ["#4a1c10", "#5a2212", "#7a3018", "#8a3a1c"]


def picture() -> str:
    E('''<svg xmlns="http://www.w3.org/2000/svg" width="704" height="896" viewBox="0 0 704 896"><defs>
<filter id="soft2" x="-50%" y="-50%" width="200%" height="200%"><feGaussianBlur stdDeviation="2.2"/></filter>
<filter id="soft6" x="-50%" y="-50%" width="200%" height="200%"><feGaussianBlur stdDeviation="7"/></filter>
<filter id="soft14" x="-50%" y="-50%" width="200%" height="200%"><feGaussianBlur stdDeviation="16"/></filter>
<filter id="paint" x="0" y="0" width="100%" height="100%"><feTurbulence type="fractalNoise" baseFrequency="0.05 0.09" numOctaves="4" seed="7" result="n"/>
<feDisplacementMap in="SourceGraphic" in2="n" scale="2.6" result="d"/>
<feColorMatrix in="n" type="matrix" values="0 0 0 0 0.008  0 0 0 0 0.008  0 0 0 0 0.01  0.7 0.5 0 0 -0.50" result="g"/>
<feComposite in="g" in2="d" operator="in" result="gg"/><feMerge><feMergeNode in="d"/><feMergeNode in="gg"/></feMerge></filter>
<linearGradient id="coat" x1="0" y1="0" x2="1" y2="1"><stop offset="0" stop-color="#41695a"/><stop offset=".4" stop-color="#1f3d35"/><stop offset="1" stop-color="#0c1b18"/></linearGradient>
<linearGradient id="coat2" x1="1" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#2f5648"/><stop offset=".6" stop-color="#17322b"/><stop offset="1" stop-color="#0c1a18"/></linearGradient>
<linearGradient id="lin" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#6a2632"/><stop offset="1" stop-color="#2c0f17"/></linearGradient>
<linearGradient id="vest" x1="0" y1="0" x2="1" y2="0"><stop offset="0" stop-color="#1a1820"/><stop offset=".45" stop-color="#3a3644"/><stop offset="1" stop-color="#17151c"/></linearGradient>
<linearGradient id="skin" x1="0" y1="0" x2="1" y2=".5"><stop offset="0" stop-color="#f1d3b2"/><stop offset=".6" stop-color="#e2b792"/><stop offset="1" stop-color="#b98462"/></linearGradient>
<linearGradient id="steel" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#f4f6f0"/><stop offset=".5" stop-color="#a7adab"/><stop offset="1" stop-color="#4d5454"/></linearGradient>
<linearGradient id="fade" x1="0" y1="0" x2="0" y2="1"><stop offset=".86" stop-color="#fff"/><stop offset=".985" stop-color="#000"/></linearGradient>
<mask id="bottom"><rect width="704" height="896" fill="url(#fade)"/></mask>
<clipPath id="face"><path d="M307 176Q304 218 319 246Q344 284 362 288Q380 286 402 250Q421 222 423 176Q420 120 366 116Q312 120 307 176Z"/></clipPath></defs>
<g mask="url(#bottom)"><g filter="url(#paint)">''')
    # ponytail behind the shoulder
    strands([(400, 150), (430, 170), (424, 200)], [(610, 420), (640, 470), (566, 500)], 150, HAIR, bend=90, w=(2, 6))
    # far coat wing and lining
    path("M470 330Q590 380 612 560Q640 740 690 896L430 896Q470 640 440 420Z", "url(#coat2)")
    path("M452 560Q500 700 540 896L400 896L410 600Z", "url(#lin)")
    folds(["M560 470Q580 660 640 890", "M520 470Q540 680 590 890"], "#0a1614", 12, 0.7, "soft6")
    folds(["M590 520Q606 690 662 880"], "#4f7f6b", 5, 0.55)
    trim("M452 560Q500 700 540 896", 6)
    # near coat wing
    path("M190 520Q150 700 60 896L330 896Q344 740 330 560Z", "url(#coat)")
    path("M330 560Q350 720 338 896L300 896Q320 720 306 580Z", "url(#lin)")
    folds(["M226 560Q196 740 130 890", "M270 580Q262 740 214 890"], "#0b1916", 14, 0.65, "soft6")
    folds(["M206 560Q172 720 98 880", "M250 580Q236 740 178 886"], "#5c8f79", 5, 0.5)
    trim("M318 570Q336 730 318 896", 6)
    # trousers, vest, shirt
    path("M306 600L456 600Q486 740 478 896L386 896L374 720L356 896L306 896Q300 740 306 600Z", "#211f29")
    folds(["M330 640Q326 760 330 890", "M440 640Q456 760 450 890"], "#4a4658", 9, 0.6, "soft6")
    path("M300 318Q370 350 446 318Q470 440 454 610Q380 634 306 610Q286 440 300 318Z", "url(#vest)")
    folds(["M330 380Q322 480 330 590", "M424 380Q432 480 424 590"], "#0b0a10", 12, 0.7, "soft6")
    for y in (420, 456, 492, 528, 564):
        E(f'<ellipse cx="380" cy="{y}" rx="6.5" ry="7" fill="#7d5a28"/><ellipse cx="378" cy="{y - 2}" rx="3" ry="3" fill="#f3dfa8"/>')
    folds(["M380 400Q384 500 380 600"], "#0b0a10", 2.5, 0.9)
    path("M300 598Q380 622 460 598L462 626Q380 652 298 626Z", "#4a2114")
    folds(["M304 606Q380 630 456 606"], "#9a5a34", 3, 0.8)
    E('<rect x="358" y="608" width="42" height="30" rx="4" fill="#8a672f"/><rect x="366" y="615" width="26" height="16" rx="2" fill="#24130c"/><path d="M360 611h38" stroke="#f0dca4" stroke-width="2.4"/>')
    # neck and cravat
    path("M334 250L332 330Q370 356 410 326L406 246Z", "#b98462")
    folds(["M340 288Q370 312 402 282"], "#6e4630", 16, 0.8, "soft6")
    path("M322 312Q370 340 420 310L432 344Q414 372 398 420Q382 444 366 420Q350 372 314 348Z", "#d9d3c2")
    folds(["M344 336Q364 372 374 420", "M404 332Q392 372 386 420", "M330 344Q352 356 366 390"], "#7c7566", 4, 0.8)
    folds(["M366 338Q378 366 380 412"], "#ffffff", 4, 0.7)
    E('<path d="M372 336l13 12-13 14-13-14z" fill="#8a672f"/><path d="M372 341l8 7-8 9-8-9z" fill="#7c2234"/><path d="M368 345l4-3 3 3" stroke="#f3c7c0" stroke-width="1.6" fill="none"/>')
    # coat body: two lapels, wide shoulders
    path("M430 306Q498 324 548 356Q590 392 588 470L556 610Q500 640 452 600Q470 470 420 350Z", "url(#coat2)")
    folds(["M500 400Q516 500 492 600"], "#0a1614", 15, 0.7, "soft6")
    trim("M424 330Q474 450 454 602", 8)
    path("M320 304Q240 322 196 356Q160 396 168 470L196 610Q250 640 312 602Q292 470 330 350Z", "url(#coat)")
    folds(["M256 400Q236 500 262 606", "M214 430Q206 520 224 600"], "#0b1916", 14, 0.65, "soft6")
    folds(["M284 400Q264 500 286 596"], "#5c8f79", 6, 0.5)
    trim("M328 330Q288 450 306 602", 8)
    # high collar
    path("M424 332Q486 306 492 226Q448 232 414 268Q402 300 424 332Z", "url(#coat2)")
    path("M424 326Q470 300 484 238Q450 246 420 274Z", "url(#lin)")
    trim("M426 334Q488 308 493 226Q450 230 414 268", 5)
    path("M322 332Q252 310 238 226Q288 230 330 270Q346 300 322 332Z", "url(#coat)")
    path("M322 326Q268 302 250 238Q290 244 326 276Z", "url(#lin)")
    trim("M320 334Q250 310 237 226Q288 228 330 270", 5)
    # far arm, hand on the scabbard
    path("M548 356Q610 390 606 480Q600 560 546 610Q500 640 470 628L456 584Q500 560 520 510Q530 440 512 390Z", "url(#coat2)")
    folds(["M586 420Q596 510 540 590"], "#4f7f6b", 7, 0.55, "soft6")
    folds(["M530 430Q540 520 490 590", "M560 520Q540 560 512 580"], "#0a1614", 9, 0.7, "soft6")
    # sword: scabbard behind the hands, hilt to the upper left
    E('<g transform="translate(404 612) rotate(27)">')
    path("M-60 -13L300 -9Q326 0 300 12L-60 15Z", "#5a1c28")
    path("M-60 -9L300 -5L300 -1L-60 -3Z", "#b0596a", opacity="0.75")
    path("M-60 8L300 6Q318 4 300 12L-60 15Z", "#250a10", opacity="0.8")
    for x in (-60, 60, 262):
        E(f'<path d="M{x} -15h20v31h-20z" fill="#8a672f"/><path d="M{x + 3} -14v28" stroke="#f0dca4" stroke-width="3"/><path d="M{x + 16} -14v28" stroke="#4a3216" stroke-width="3"/>')
    path("M300 -10Q334 0 300 13Z", "#c9a45e")
    path("M-116 -7L-58 -8L-58 8L-116 7Z", "url(#steel)")
    path("M-116 -38Q-98 -22 -104 0Q-98 24 -116 40Q-134 26 -128 0Q-134 -24 -116 -38Z", "#a8803e")
    path("M-116 -34Q-108 -18 -112 0Q-108 20 -116 34", stroke="#f6e6b6", stroke_width="4")
    path("M-222 -9L-124 -10L-124 10L-222 9Z", "#1f1a22")
    for i in range(7):
        x = -216 + i * 13
        E(f'<path d="M{x} -10l11 20M{x + 11} -10l-11 20" stroke="#8c7a5c" stroke-width="3" opacity=".9"/>')
    path("M-222 -12Q-244 -12 -244 0Q-244 13 -222 12Z", "#a8803e")
    path("M-238 -4Q-230 -10 -222 -9", stroke="#f6e6b6", stroke_width="3")
    E("</g>")

    def glove(x, y, rot, flip=1):
        E(f'<g transform="translate({x} {y}) rotate({rot}) scale({flip} 1)">')
        path("M-34 -24Q-4 -34 26 -24Q40 -8 34 20Q10 34 -26 26Q-42 4 -34 -24Z", "#2a2530")
        for k in range(4):
            yy = -19 + k * 12
            path(f"M-6 {yy - 7}Q26 {yy - 11} 34 {yy}Q32 {yy + 8} 4 {yy + 7}Z", "#3a3442")
            path(f"M4 {yy - 6}Q24 {yy - 8} 30 {yy - 1}", stroke="#8b8298", stroke_width="2.4", opacity="0.85")
            path(f"M2 {yy + 7}Q24 {yy + 8} 33 {yy + 2}", stroke="#0c0a10", stroke_width="2.4")
        path("M-30 -26Q-8 -44 14 -32Q18 -24 2 -20Q-12 -18 -26 -10Z", "#332d3a")
        path("M-24 -28Q-6 -40 10 -31", stroke="#8b8298", stroke_width="2.4", opacity="0.8")
        E("</g>")
    glove(456, 640, 30, -1)
    path("M470 582Q506 590 520 624Q506 650 480 660Q486 620 456 596Z", "url(#coat2)")
    trim("M462 592Q488 616 480 660", 7)
    # near arm crossing to the hilt, short mantle on the shoulder
    path("M196 356Q138 392 126 480Q122 560 162 596Q190 610 214 592L262 540Q236 520 222 494Q240 440 236 392Z", "url(#coat)")
    folds(["M200 440Q180 520 212 566", "M160 470Q150 540 178 580"], "#0b1916", 10, 0.7, "soft6")
    folds(["M148 450Q136 530 160 576"], "#6b9d86", 7, 0.6, "soft6")
    path("M168 560Q196 520 250 520L276 556Q240 566 214 604Z", "url(#coat)")
    trim("M250 516Q272 534 278 560", 8)
    glove(286, 548, 24)
    path("M322 312Q236 306 186 344Q136 384 128 456Q190 440 240 460Q286 410 322 330Z", "url(#coat)")
    folds(["M284 330Q220 370 196 440", "M244 326Q184 364 160 440"], "#0b1916", 9, 0.6, "soft6")
    folds(["M264 326Q204 364 178 436", "M306 326Q250 372 222 446"], "#6b9d86", 6, 0.55, "soft2")
    trim("M322 330Q286 410 240 460Q190 440 128 456", 8)
    # head
    strands([(312, 130), (296, 170), (306, 220)], [(282, 250), (268, 300), (300, 320)], 70, HAIR_D, bend=-14)
    path("M307 176Q304 218 319 246Q344 284 362 288Q380 286 402 250Q421 222 423 176Q420 120 366 116Q312 120 307 176Z", "url(#skin)")
    E('<g clip-path="url(#face)">')
    path("M400 130Q396 200 398 226Q388 262 366 292L440 300L440 130Z", "#8f5c42", opacity="0.55", filter="url(#soft6)")
    path("M300 130Q360 150 430 130L430 172Q360 160 300 176Z", "#7a4a34", opacity="0.65", filter="url(#soft6)")
    path("M330 262Q360 300 396 262L396 300L330 300Z", "#8f5c42", opacity="0.5", filter="url(#soft6)")
    path("M312 214Q322 236 336 250", stroke="#a87050", stroke_width="9", opacity="0.5", filter="url(#soft6)")
    path("M318 236Q330 252 342 266", stroke="#8f5c42", stroke_width="10", opacity="0.55", filter="url(#soft6)")
    path("M326 208Q338 220 346 216", stroke="#ffe9cf", stroke_width="9", opacity="0.55", filter="url(#soft6)")
    E("</g>")
    # nose, mouth
    path("M362 176Q354 206 349 220Q354 229 366 227", stroke="#8a563c", stroke_width="2.4", opacity="0.85")
    path("M361 180Q356 204 354 216", stroke="#fff0dc", stroke_width="4", opacity="0.6", filter="url(#soft2)")
    path("M350 226Q360 233 372 225", stroke="#6e3c2a", stroke_width="2.6", opacity="0.7")
    path("M342 249Q356 245 363 248Q372 245 386 250", stroke="#6b3228", stroke_width="3")
    path("M348 254Q362 262 378 254", stroke="#b5735c", stroke_width="4", opacity="0.6", filter="url(#soft2)")
    path("M350 268Q362 273 374 267", stroke="#8a563c", stroke_width="3", opacity="0.5", filter="url(#soft2)")
    # eyes: narrow, level, pale green
    for cx, w in ((336, 16), (386, 15)):
        s = 1 if cx < 360 else -1                          # +1 = his right eye; inner corner sits lower
        ix, ox, iy, oy = cx + s * w, cx - s * w, 199, 195
        lid = f"M{ox} {oy}Q{cx - s * 3} 186 {ix} {iy}"
        E(f'<clipPath id="eye{cx}"><path d="{lid}Q{cx} 205 {ox} {oy}Z"/></clipPath><g clip-path="url(#eye{cx})">')
        path(f"M{cx - 24} 180h48v30h-48z", "#d9cdb8")
        E(f'<circle cx="{cx - 2}" cy="195" r="7" fill="#4d7a63"/><circle cx="{cx - 2}" cy="195" r="7" fill="none" stroke="#10241d" stroke-width="2"/><circle cx="{cx - 2}" cy="195" r="2.8" fill="#070908"/>')
        path(f"M{cx - 24} 184h48v8h-48z", "#2a130c", opacity="0.55", filter="url(#soft2)")
        E(f'<circle cx="{cx - 4.5}" cy="193.5" r="1.6" fill="#fff"/></g>')
        path(lid, stroke="#1d0c08", stroke_width="3.6", stroke_linecap="round")
        path(f"M{ox + s * 4} {oy + 5}Q{cx} 207 {ix - s * 3} {iy + 2}", stroke="#8a563c", stroke_width="1.6", opacity="0.8")
        path(f"M{ox - s} {oy - 7}Q{cx} 179 {ix} {iy - 7}", stroke="#7a4630", stroke_width="2", opacity="0.7")
        path(f"M{ix + s} 187Q{cx - s * 2} 176 {ox - s * 6} 178Q{cx - s * 4} 170 {ix + s} 181Z", "#5a2212")
    path("M404 212L392 236", stroke="#a5604a", stroke_width="2.6", opacity="0.8")                       # old duelling scar
    # hair: swept back from the brow, loose fringe over one side
    strands([(320, 116), (366, 78), (414, 122)], [(300, 196), (290, 120), (430, 190)], 60, HAIR_D, bend=6, w=(3, 8))
    path("M304 168Q300 108 366 88Q428 92 432 160Q436 190 428 214Q424 172 404 146Q372 128 340 144Q314 156 304 200Z", "#8a3a1c")
    strands([(336, 136), (366, 112), (402, 128)], [(302, 118), (366, 66), (444, 130)], 90, HAIR, bend=4, w=(2, 5))
    strands([(398, 118), (426, 140), (432, 176)], [(430, 200), (440, 214), (426, 246)], 60, HAIR, bend=12, w=(1.5, 4))
    strands([(366, 98), (346, 100), (326, 116)], [(330, 186), (310, 190), (296, 236)], 70, HAIR, bend=-26, w=(1.5, 4.5))
    strands([(372, 100), (384, 100), (396, 106)], [(372, 172), (392, 160), (414, 178)], 22, HAIR[2:5], bend=14, w=(1.5, 3.5))
    strands([(340, 100), (370, 84), (404, 100)], [(322, 128), (360, 108), (420, 136)], 34, ["#e8a668", "#f0b87c", "#d98a4e"], bend=0, w=(1, 2.4), op=(0.4, 0.8))
    E("</g></g></svg>")
    return "\n".join(out)


if __name__ == "__main__":
    open(sys.argv[1], "w", encoding="utf8").write(picture())
