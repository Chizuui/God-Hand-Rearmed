"""OPTIONS category titles for categories K's PSD has no group for (DEBUG, CREDITS), built from the letters of the titles
make_splash.py made (title_<name>.png): each letter cut out of a title that has it, set side by side at the titles' own
spacing, and the orange glow around the letters re-made for the new word, as a function of how much letter is nearby
(the glow, measured on the existing titles, is a blur of the letters: deeper in a counter, brighter).

A letter no title has (B) is drawn from a mask: P's bowl over a second P's bowl, the stem down to the baseline, its rim,
red inner shadow and dark fill measured on the existing letters, the specks of the two P's laid over it (Lighten).

    python tools/options/make_title_letters.py [--dir resources/options] [--check]

--check rebuilds DISPLAY from its own letters and prints how far the re-made glow is from K's (mean |diff| / 255).
Then make_title_blur.py makes the blurred twins.
"""
import argparse, os
import numpy as np
from PIL import Image
from scipy import ndimage as nd

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SOURCES = ('presets', 'controls', 'display', 'graphics', 'interface', 'gameplay', 'sound', 'options')
HALO = np.array([170, 56, 16])
GAP = 38          # px between letters' boxes (the titles' median)
EDGE = 3          # source pixels kept this far past a letter's mask (its anti-aliased rim)
SIGMA = 22.0      # the glow's blur (fitted: --check)
BINS = 256
DEEP = 22         # px inside a letter: past its rim and red shadow (the B's specks only there)
# The words: per letter, the title (and which of its letters) it comes from; no title's letter twice in one word.
WORDS = {
    'credits': [('controls', 0), ('presets', 1), ('presets', 2), ('display', 0), ('graphics', 5), ('interface', 2),
                ('sound', 0)],
    'debug': [('display', 0), ('interface', 3), 'B', ('sound', 2), ('graphics', 0)],
}


def letters_of(path):
    """The title's RGBA and its letters, left to right: (mask over the canvas, bbox slices)."""
    im = np.asarray(Image.open(path).convert('RGBA')).astype(np.float32)
    rgb, a = im[..., :3], im[..., 3]
    halo = (a < 250) | (np.abs(rgb - HALO).max(-1) < 30)
    lab, k = nd.label(halo)
    sizes = nd.sum(np.ones_like(a), lab, range(1, k + 1))
    keep = np.zeros(k + 1, bool)
    keep[1:] = sizes > 1500        # counters; smaller halo-coloured bits inside a letter are its specks
    keep[lab[0, 0]] = True
    mask = nd.binary_opening(~keep[lab], iterations=2)
    ll, _ = nd.label(mask)
    objs = [(i, o) for i, o in enumerate(nd.find_objects(ll), 1) if o[0].stop - o[0].start > 200]
    objs.sort(key=lambda t: t[1][1].start)
    return im, mask, [(ll == i, o) for i, o in objs]


def fit_glow(titles):
    """RGBA of the glow by the blurred letters' value (BINS steps), from every title's non-letter pixels."""
    acc = np.zeros((BINS, 4))
    cnt = np.zeros(BINS)
    for im, mask, _ in titles.values():
        g = nd.gaussian_filter(mask.astype(np.float32), SIGMA)
        out = ~nd.binary_dilation(mask, iterations=EDGE)
        b = np.clip((g[out] * (BINS - 1)).astype(int), 0, BINS - 1)
        px = im[out].copy()
        px[:, :3] *= px[:, 3:4] / 255.0  # premultiplied
        np.add.at(acc, b, px)
        np.add.at(cnt, b, 1)
    filled = cnt > 0
    idx = np.arange(BINS)
    table = np.stack([np.interp(idx, idx[filled], acc[filled, c] / cnt[filled]) for c in range(4)], -1)
    return table


def glow(mask, table):
    g = nd.gaussian_filter(mask.astype(np.float32), SIGMA)
    t = table[np.clip((g * (BINS - 1)).astype(int), 0, BINS - 1)]
    a = t[..., 3:4]
    rgb = np.where(a > 1e-3, t[..., :3] / np.maximum(a, 1e-3) * 255.0, 0.0)
    return np.concatenate([rgb, a], -1)


def fit_rim(titles):
    """A letter's look by how deep a pixel is inside it, for edges facing up/left (lit) and down/right (the red inner
    shadow): two tables of RGB by depth (px), from every title's letters."""
    px = {s: [[] for _ in range(40)] for s in (-1, 1)}
    for im, mask, _ in titles.values():
        d, facing = depth_facing(mask)
        for side in (-1, 1):
            sel = mask & (d < 40) & (side * facing > 0.8)
            for b, p in zip(d[sel].astype(int), im[..., :3][sel]):
                px[side][b].append(p)
    # the median: the specks are a minority at every depth
    return {s: np.array([np.median(v, 0) if v else [10, 4, 2] for v in px[s]]) for s in (-1, 1)}


def depth_facing(mask):
    """Per letter pixel: its distance to the edge, and which way that nearest edge faces (its outward normal . (1, 1)/
    sqrt2: -1 up/left, +1 down/right)."""
    d, (iy, ix) = nd.distance_transform_edt(mask, return_indices=True)
    g = nd.gaussian_filter(mask.astype(np.float32), 4.0)
    gy, gx = np.gradient(g)
    facing = -(gx + gy) / (np.hypot(gx, gy) + 1e-6) / np.sqrt(2)
    # the nearest edge pixel's facing, measured just outside it (where the gradient is)
    return d, facing[np.clip(iy, 0, mask.shape[0] - 1), np.clip(ix, 0, mask.shape[1] - 1)]


def draw_letter(mask, tabs, base):
    """RGB of a letter from its mask: rim and shadow by depth, blended by which way the edge faces."""
    d, facing = depth_facing(mask)
    w = np.clip((facing + 1) / 2, 0, 1)[..., None]
    di = np.clip(d.astype(int), 0, 39)
    rgb = tabs[-1][di] * (1 - w) + tabs[1][di] * w
    rgb[d >= 39] = base
    return rgb


def build_b(titles, tabs, base):
    """B: P's bowl (from one title) over a second P's bowl (another), the stem to the baseline. Returns the canvas-size
    RGBA and mask, its letters' top where the P's is."""
    def resize(a, size):
        return nd.zoom(a, (size[0] / a.shape[0], size[1] / a.shape[1]) + (1,) * (a.ndim - 2), order=1)

    def bowl_of(name, i):
        """A P's bowl (rows down to its lower stroke's bottom), its mask and its specks (only what lies deep inside
        the whole P: not its rims and shadow), and the lower stroke's height."""
        im, _, ls = titles[name]
        m, o = ls[i]
        m, px = m[o], im[o]
        h = m.shape[0]
        stem_right = np.nonzero(m[h // 2 + 60])[0].max()  # the stem alone, low down
        bowl = np.nonzero(m[:, stem_right + 20:].any(1))[0].max() + 1
        bar = bowl - np.nonzero(~m[:bowl, stem_right + 40])[0].max() - 1
        deep = nd.distance_transform_edt(np.pad(m, 1))[1:-1, 1:-1] > DEEP  # padded: the box's edge is outside
        specks = np.where(deep[..., None], px[..., :3], 0)[:bowl]
        # faded out towards the cut, so no speck ends in a straight line across the middle stroke
        specks *= np.clip((bowl - 1 - np.arange(bowl)) / 40.0, 0, 1)[:, None, None]
        return m[:bowl], specks, bar, h

    ma, sa, bar, h = bowl_of('graphics', 3)
    mb, sb, _, _ = bowl_of('presets', 0)
    w = ma.shape[1]
    # the top bowl smaller than the lower, as the font's B: 0.47 / 0.53 of the letter, the middle stroke shared
    top_h = int(round((h + bar) * 0.47))
    low_h = h + bar - top_h
    parts = ((ma, sa, 0, top_h, w), (mb, sb, h - low_h, low_h, int(round(w * 1.04))))
    W = max(p[4] for p in parts)
    mask = np.zeros((h, W), bool)
    specks = np.zeros((h, W, 3), np.float32)
    for m, s, y0, ph, pw in parts:
        mask[y0:y0 + ph, :pw] |= resize(m.astype(np.float32), (ph, pw)) > 0.5
        specks[y0:y0 + ph, :pw] = np.maximum(specks[y0:y0 + ph, :pw], resize(s, (ph, pw)))
    mask = nd.binary_closing(mask, iterations=3)
    rgb = draw_letter(np.pad(mask, 2), tabs, base)[2:-2, 2:-2]
    # the P's specks, Lighten (as make_splash.py), kept clear of the B's own rims and shadow
    deep = (nd.distance_transform_edt(mask) > DEEP)[..., None]
    rgb = np.where(deep, np.maximum(rgb, specks), rgb)
    # only the letter (its edge anti-aliased): the rest is the word's glow, as round the copied letters
    alpha = np.clip(nd.gaussian_filter(mask.astype(np.float32), 0.8) * 2 - 0.5, 0, 1) * 255.0
    rgba = np.concatenate([rgb, alpha[..., None]], -1)
    pad = ((EDGE, EDGE), (EDGE, EDGE))
    return np.pad(rgba, pad + ((0, 0),)), np.pad(mask, pad)


def compose(word, titles, table, tabs, base):
    H, W = next(iter(titles.values()))[1].shape
    parts = []  # (rgba crop, mask crop, top row)
    for spec in word:
        if spec == 'B':
            rgba, m = build_b(titles, tabs, base)
            _, _, ls = titles['display']
            parts.append((rgba, m, ls[3][1][0].start - EDGE))
            continue
        name, i = spec
        im, _, ls = titles[name]
        m, o = ls[i]
        y0, y1 = o[0].start - EDGE, o[0].stop + EDGE
        x0, x1 = o[1].start - EDGE, o[1].stop + EDGE
        keep = nd.binary_dilation(m, iterations=EDGE)[y0:y1, x0:x1]
        parts.append((np.where(keep[..., None], im[y0:y1, x0:x1], 0), m[y0:y1, x0:x1], y0))
    total = sum(p[1].shape[1] for p in parts) + GAP * (len(parts) - 1) - 2 * EDGE * (len(parts) - 1)
    x = (W - total) // 2
    mask = np.zeros((H, W), bool)
    letters = np.zeros((H, W, 4), np.float32)
    for rgba, m, y in parts:
        h, w = m.shape
        mask[y:y + h, x:x + w] |= m
        sel = rgba[..., 3] > 0
        letters[y:y + h, x:x + w][sel] = rgba[sel]
        x += w + GAP - 2 * EDGE
    g = glow(mask, table)
    # the letters over the new glow (their anti-aliased rims already hold K's glow)
    al, ag = letters[..., 3:4] / 255.0, g[..., 3:4] / 255.0
    a = al + ag * (1 - al)
    rgb = (letters[..., :3] * al + g[..., :3] * ag * (1 - al)) / np.maximum(a, 1e-6)
    return np.concatenate([rgb, a * 255.0], -1)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--dir', default=os.path.join(ROOT, 'resources/options'))
    ap.add_argument('--check', action='store_true')
    a = ap.parse_args()
    titles = {n: letters_of(os.path.join(a.dir, 'title_%s.png' % n)) for n in SOURCES}
    table = fit_glow(titles)
    tabs = fit_rim(titles)
    base = np.array([10.0, 4.0, 2.0])
    if a.check:
        im, mask, _ = titles['display']
        g = glow(mask, table)
        out = ~nd.binary_dilation(mask, iterations=EDGE) & (im[..., 3] > 0)
        print('glow vs K: mean |diff| %.4f' % (np.abs(g[out] - im[out]).mean() / 255.0))
        return
    for name, word in WORDS.items():
        img = compose(word, titles, table, tabs, base)
        Image.fromarray(np.clip(img + 0.5, 0, 255).astype(np.uint8), 'RGBA').save(
            os.path.join(a.dir, 'title_%s.png' % name), optimize=True)
        print(name)


if __name__ == '__main__':
    main()
