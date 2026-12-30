# sound.py PLAYED.raw COUNT: is the sound of tests/src/play.c in what was played (16 bits, stereo) COUNT times, each frame once?
# It comes at -22.5 dB, the phone's own volume to begin with, and Windows fades the first 10 ms in: those are not compared.
# Silence in between, where the player was late, is no loss; it is said on stderr only.
import array, sys

FRAMES, FADE, LEVEL = 3 * 48000, 960, 10 ** (-22.5 / 20)
x, known = 1, []
for _ in range(FRAMES):
    x = (x * 1103515245 + 12345) & 0xFFFFFFFF
    known.append(((1000 + (x >> 16) % 8000) * LEVEL, -(1000 + (x >> 8) % 8000) * LEVEL))
played = array.array("h")
with open(sys.argv[1], "rb") as f:
    played.frombytes(f.read())
frames = list(zip(played[::2], played[1::2]))


def fits(at, k, n=1):  # Windows adds a noise of up to 2 when it rounds
    return at + n <= len(frames) and 0 <= k and k + n <= FRAMES and all(
        abs(frames[at + i][s] - known[k + i][s]) <= 3 for i in range(n) for s in (0, 1))


at = 0
for n in range(1, int(sys.argv[2]) + 1):
    while at < len(frames) and frames[at] == (0, 0):
        at += 1
    begin = next((i for i in range(at, min(at + 48000, len(frames))) if fits(i, FADE, 8)), None)
    if begin is None:
        print(f"sound {n}: NOT FOUND")
        continue
    k, at, lost, twice, wrong, silent = FADE, begin, 0, 0, 0, 0
    while k < FRAMES and at < len(frames):
        if fits(at, k):
            k, at = k + 1, at + 1
        elif frames[at] == (0, 0):
            silent, at = silent + 1, at + 1
        else:  # does it go on somewhere else?
            to = next((k + d for a in range(1, 9600) for d in (a, -a) if fits(at, k + d, 8)), None)
            if to is None:
                wrong, k, at = wrong + 1, k + 1, at + 1
            else:
                lost, twice, k = lost + max(0, to - k), twice + max(0, k - to), to
    print(f"sound {n}: heard to frame {k}, {lost} lost, {twice} twice, {wrong} wrong")
    if silent:
        print(f"sound {n}: {silent} frames of silence in between", file=sys.stderr)
print("nothing else is played" if not any(abs(v) > 3 for v in played[2 * at:]) else "THERE IS MORE")
