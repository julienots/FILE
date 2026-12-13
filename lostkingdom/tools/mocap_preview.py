"""Contact sheet of a retargeted clip on the game skeleton (side and front views), for checking a retarget by eye."""
import numpy as np
from PIL import Image, ImageDraw
from mocap_lib import game_world, PARENT, NAMES

COL = {"L": (90, 170, 255), "R": (255, 120, 90)}


def sheet(clip, path, n=12, size=150, title="", travel=False):
    q, root = clip["q"], clip["root"].copy()
    if travel and clip.get("travel") is not None:
        root = root + clip["travel"] * [1, 0, 1]
    pos, _ = game_world(q, root)
    F = q.shape[0]
    idx = np.linspace(0, F - 1, n).astype(int)
    img = Image.new("RGB", (size * n, size * 2 + 16), (24, 24, 28))
    d = ImageDraw.Draw(img)
    d.text((4, 2), title, fill=(230, 230, 230))
    for k, f in enumerate(idx):
        for row, (ax, sgn) in enumerate([(2, 1), (0, -1)]):   # side view (z right), front view (x mirrored)
            ox, oy = k * size + size // 2, 16 + row * size + size - 8
            s = size / 2.3
            c = pos[f].copy()
            cx = c[0, ax]
            d.line([(k * size, oy), (k * size + size, oy)], fill=(60, 60, 60))
            for b in range(len(NAMES)):
                p = PARENT[b]
                if p < 0 or NAMES[b].startswith("prop"): continue
                a1 = (ox + sgn * (c[p, ax] - cx) * s, oy - c[p, 1] * s)
                a2 = (ox + sgn * (c[b, ax] - cx) * s, oy - c[b, 1] * s)
                col = COL.get(NAMES[b][-1], (230, 230, 230))
                d.line([a1, a2], fill=col, width=3)
            hx, hy = ox + sgn * (c[4, ax] - cx) * s, oy - c[4, 1] * s
            d.ellipse([hx - 6, hy - 2, hx + 6, hy + 10], outline=(230, 230, 230))
            # facing marker (+Z) on the head
            d.text((k * size + 3, 16 + row * size + 2), f"{f}", fill=(140, 140, 140))
    img.save(path)
