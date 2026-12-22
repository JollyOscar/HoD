"""Card pickup jingles (original 8-bit sounds, no samples): python gen_card_pickup.py blue|green|gold OUT.wav"""
import array, math, random, sys, wave
SR = 44100
kind, path = sys.argv[1:3]
LEN = {"blue": 1.1, "green": 1.6, "gold": 2.5}[kind]
N = int(SR * LEN)
L, R = [0.0] * N, [0.0] * N
rng = random.Random(3)
hz = lambda m: 440 * 2 ** ((m - 69) / 12)
def put(t0, pan, s):
    i, gl, gr = int(t0 * SR), math.sqrt(1 - pan), math.sqrt(pan)
    for k, v in enumerate(s[:N - i]):
        L[i + k] += v * gl; R[i + k] += v * gr
def synth(dur, fn):
    return [fn(k / SR) for k in range(int(dur * SR))]
def pulse(m, dur, g, duty, dec=3.2):
    f = hz(m)
    return synth(dur, lambda t: g * (1 if ((t + (.00012 * (1 - math.cos(38 * (t - .12))) if t > .12 else 0)) * f) % 1 < duty else -1) * math.exp(-t * dec) * min(1, (dur - t) / .01))
def note(t0, m, d, low, dec=3.2):
    put(t0, .42, pulse(m, d, .4, .25, dec)); put(t0, .6, pulse(low, d, .28, .125, dec))
def hit(t0, m, g=1.0, dur=.5, dec=6):       # triangle bass + noise crash
    put(t0, .5, synth(dur, lambda t: .7 * g * math.exp(-t * dec) * (4 * abs((t * hz(m)) % 1 - .5) - 1)))
    put(t0, .5, synth(.12, lambda t: .5 * g * math.exp(-t * 35) * rng.choice((-1, 1))))
def arp(t0, notes, dur, g, dec):            # chip-style chord: the notes cycled very fast
    for k in range(int(dur / .03)):
        put(t0 + .03 * k, .25 if k % 2 else .75, pulse(notes[k % len(notes)], .03, g * math.exp(-.03 * k * dec), .5, 0))
def roll(t0, n, step, g):                   # snare roll getting louder
    for k in range(n):
        put(t0 + step * k, .5, synth(step, lambda t: g * (k + 1) / n * math.exp(-t * 45) * rng.choice((-1, 1))))
def run(t0, up, last, dec=3.2):             # the theme: four quick notes into a held one
    for k, m in enumerate((74, 79, 83, 81)): note(t0 + .06 * k, m + up, .06, m + up - 12)
    note(t0 + .24, 86 + up, last, 81 + up, dec)
if kind == "blue":
    run(0, 0, .75); hit(.24, 43)
elif kind == "green":                       # the theme, answered higher, with a shimmering chord
    run(0, 0, .12); hit(.24, 43, .8, .2, 9)
    for k, m in enumerate((83, 86, 88)): note(.36 + .06 * k, m, .06, m - 12)
    note(.54, 91, .85, 86, 2.8); hit(.54, 43, 1.25, .8, 4.5); arp(.54, (79, 83, 86, 91), .9, .2, 2.6)
else:                                       # the theme three times, a step higher each time, then the big finish
    run(0, 0, .14); hit(.24, 43, .9, .2, 9)
    run(.40, 2, .14); hit(.64, 45, 1.0, .2, 9)
    roll(.80, 8, .03, .5)
    run(.80, 4, 1.25, 1.9); hit(1.04, 47, 1.5, 1.1, 3.2); hit(1.04, 35, .9, 1.1, 3.2)
    put(1.04, .3, synth(1.2, lambda t: .3 * math.exp(-t * 3.5) * rng.uniform(-1, 1)))
    arp(1.04, (83, 87, 90, 95), 1.3, .24, 1.8)
    note(1.22, 87, .09, 83); note(1.34, 90, .09, 87); note(1.46, 95, .8, 90, 2.4); hit(1.46, 47, .9, .6, 5)
mono = [(a + b) * .5 for a, b in zip(L, R)]                    # a touch of room
for c, delays in ((L, (1557, 1617, 1491, 1422)), (R, (1580, 1640, 1514, 1445))):
    acc = [0.0] * N
    for d in delays:
        y = mono[:]
        for i in range(d, N): y[i] += .8 * y[i - d]
        for i in range(d, N): acc[i] += y[i - d]
    for g, d in ((.7, 225), (.7, 556)):
        y = [0.0] * N
        for i in range(N): y[i] = -g * acc[i] + (acc[i - d] + g * y[i - d] if i >= d else 0)
        acc = y
    for i in range(N): c[i] += .06 * .22 * acc[i]
for c in (L, R):
    for i in range(N): c[i] = math.tanh(c[i]) * min(1, (N - i) / (.2 * SR))
peak = max(max(map(abs, L)), max(map(abs, R)))
out = array.array("h", (int(v / peak * .9 * 32767) for lr in zip(L, R) for v in lr))
if sys.byteorder == "big": out.byteswap()
with wave.open(path, "wb") as w:
    w.setnchannels(2); w.setsampwidth(2); w.setframerate(SR); w.writeframes(out.tobytes())
