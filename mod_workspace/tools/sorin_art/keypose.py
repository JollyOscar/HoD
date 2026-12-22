"""Sorin's standing pose, placed pixel by pixel (original art): the style target for his redraw.

Built to the proportions of the game's cast: 44 to 46 px tall, small head, broad shoulders, wide stance,
light from the left, long folds in hard light and dark runs. The outline is added around the picture.
Not used by the build yet.
"""
PALETTE = {
    'k': (12, 14, 18),
    '1': (18, 30, 34),
    '2': (36, 62, 60),
    '3': (72, 106, 92),
    '4': (142, 168, 140),
    'd': (30, 26, 38),
    'D': (66, 62, 82),
    'L': (140, 136, 154),
    's': (156, 96, 74),
    'S': (236, 190, 150),
    'r': (92, 42, 28),
    'R': (190, 104, 56),
    'g': (168, 126, 62),
    'm': (104, 30, 44),
    'w': (236, 238, 228),
    'h': (120, 62, 38),
    'H': (232, 160, 96),
}
STAND = """
......................
........r..rr.........
.......rRrRHRr........
.....rrRRHRRHRr.......
.......rRRrRRSs.......
.....rrRRrrSSSs.......
.......rRrskksk.......
......rrrrsSsS........
.......23rssSs.2......
......342rsSs.32......
.....4321.sss.133.....
...34433g1dsSd1g3322..
..3443332g1ddd1g32332.
..44324332ghdd1g23132.
..432.2321gdhhd1g2.132
.3432.1332gDdhh1g3.132
.3432..321gDddh1g2.122
.4432..321ghDdd1g1.132
.3421..131gdhhd1g1.122
.hhgh..231hhhgwhg1.hgh
.3432..2311hhhhh13.132
.3322..33211gDdd32.122
.4321.34321dgDdd32.121
.g4gg.3432.DLDdDD3.ggg
.1DD..3432.DLDdDLD1.DD
.dDDd.4431dDLddDLD1dDd
..dd.34432dDLd.dDL1.d.
.....34432dDDd.dDL21..
.....44321dDDd.dDD321..
....343321DDd...dDL32..
....344321hhg...hhg32..
....443211DDd...dDD21..
....44321dDDd...dDD21..
...344321dDd.....dDD1..
...34432.dDd.....dDD2..
...gggg..dDd.....dDDgg.
.........dDd......dDd..
........hhg.......hhg..
........DLd.......dDd..
........DDd.......dDLd.
.......DLd.........DLd.
.......DLd.........dDd.
......DLDd.........dDLd
.....LLDd..........dDDLL
"""
