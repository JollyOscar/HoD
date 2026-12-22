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
    'L': (120, 122, 146),
    's': (156, 96, 74),
    'S': (236, 190, 150),
    'r': (104, 48, 30),
    'g': (196, 146, 80),
    'w': (236, 238, 228),
    'y': (178, 186, 204),
}
STAND = """
........y.wwy......
......yywLwwy......
.....ywwLwwLwy.....
....yywLwwLwLS.....
......ywLLLssS.....
.....yyLLsskkS.....
.......LLssSSS.....
......2..ssSS......
.....342.ssS.32....
....4321gdsdg332...
...44332gddDg2332..
..443321gdDDg2332..
..432.321grDg2.32..
..432.321gdrg2.32..
..443.321gdrg1.132.
.432..321gdDg1.132.
.432..231gdDg1.132.
.rgr..231rrwr1.rgr.
.432..331rdrr2.132.
.432.3321dLdD2.122.
.ggg.3431dLDd31ggg.
.dDd.3431DLdDL1dDd.
.dD..3431DLdDL2.Dd.
..d..3421DLd.DL2.d.
.....4321DLd.DL2...
....34321DDd.dL21..
....34321DDd.dDL2..
....4432.DDd.dDL2..
....4431.rrg.rgD2..
...34321.DDd..dDD1.
...34321.DDd..dDD1.
...34321.DDd..dDD1.
...3431.dDd...dDD2.
...4431.dDd....DDd.
...ggg..dDd....dDg.
........dDd....dDd.
.......rrg.....rrg.
.......DLd......DLd
.......DLd......DLd
.......DLd......dDd
.......DDd......dDLd
......DLd........DLd
......DLd........dDd
.....DLDd........dDLd
....LLDd.........dDDLL
"""
