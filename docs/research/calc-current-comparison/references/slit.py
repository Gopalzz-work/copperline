# The highest mean of J^2 over J in a square window of side 1 near the end of a slit
# without width, for J = 1 / sqrt(r): integral of 1/r divided by integral of 1/sqrt(r).
# The slit is at x < 0, y = 0. The window moves along the slit. Polar integration:
# integral over the angle of R(t) and of (2/3) R(t)^1.5, for a window that contains 0.
import numpy as np
def mean(c, n=400000):
    t = (np.arange(n) + .5) / n * 2 * np.pi
    x, y = np.cos(t), np.sin(t)
    rx = np.where(x > 0, (c + .5) / np.where(x > 0, x, 1), (c - .5) / np.where(x < 0, x, -1))
    r = np.minimum(np.where(abs(x) < 1e-15, np.inf, rx), .5 / np.maximum(abs(y), 1e-300))
    return r.sum() / (2 / 3 * (r ** 1.5)).sum()
if __name__ == "__main__":
    values = [(mean(c), c) for c in np.linspace(-.45, .45, 91)]
    print("highest mean %.4f / sqrt(side) with the middle of the window at %.2f" % max(values))
    track, depth, side = 5., .69, .05
    density = np.sqrt(2 * track * np.tan(np.pi * depth / 2 / track) / (2 * np.pi * side))
    print("track 5 mm, slit 0.69 mm, window 0.05 mm, 1 A, 35 um: %.2f A/mm2"
          % (max(values)[0] * density / track / .035))
