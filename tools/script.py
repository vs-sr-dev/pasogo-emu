"""Turn a button script into pasogo-cli --keys arguments.

    script.py START "A D R R R R R A ..."   (U D L R A B; wN waits N frames)

Each press holds for 10 frames (0.14 s) and then lets go for 20. A press while the game
redraws a screen (a menu takes about a second to draw) is not seen: wait it out first."""
import sys
HOLD, GAP = 10, 20
codes = {'U': 1, 'D': 2, 'L': 4, 'R': 8, 'A': 16, 'B': 32}
f = int(sys.argv[1]); out = []
for t in sys.argv[2].split():
    if t[0] == 'w':
        f += int(t[1:]); continue
    out += ["--keys", "%d:%d" % (f, codes[t])]; f += HOLD
    out += ["--keys", "%d:0" % f]; f += GAP
print(' '.join(out))
