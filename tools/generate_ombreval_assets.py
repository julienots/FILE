#!/usr/bin/env python3
"""Generates the original assets of "Ombreval" (AGR ENGINE 2.5D action-RPG template):
characters (wolf, shadow mage, the Guardian boss, three villagers), items (moon herb, ambrefer
shard, Echo), projectiles, shrine, well, interface icons in assets/games/ombre/, and two sounds
plus the village music in assets/audio/. Everything is drawn / synthesized here, deterministic.
Only writes the files listed below.

    python3 tools/generate_ombreval_assets.py      # requires Pillow
"""
import math
import os
import random
import struct
import wave

from PIL import Image, ImageDraw, ImageFilter

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "editor", "resources", "templates", "assets")
OUT, AUDIO = os.path.join(ROOT, "games", "ombre"), os.path.join(ROOT, "audio")
RATE = 22050
SS = 4
OUTLINE = (34, 30, 44, 255)


def cv(w, h=None):
    h = h or w
    img = Image.new("RGBA", (w * SS, h * SS), (0, 0, 0, 0))
    return img, ImageDraw.Draw(img)


def put(img, name):
    w, h = img.size
    img.resize((w // SS, h // SS), Image.LANCZOS).save(os.path.join(OUT, name + ".png"), optimize=True)
    print(name + ".png")


def sh(c, k, a=None):
    return tuple(max(0, min(255, int(v * k))) for v in c[:3]) + (a if a is not None else (c[3] if len(c) > 3 else 255),)


def el(d, cx, cy, rx, ry, fill, outline=None, width=0):
    d.ellipse([(cx - rx) * SS, (cy - ry) * SS, (cx + rx) * SS, (cy + ry) * SS], fill=fill, outline=outline, width=width * SS)


def rc(d, x0, y0, x1, y1, fill, r=0, outline=None, width=0):
    d.rounded_rectangle([x0 * SS, y0 * SS, x1 * SS, y1 * SS], radius=r * SS, fill=fill, outline=outline, width=width * SS)


def pg(d, pts, fill, outline=None, width=0):
    d.polygon([(x * SS, y * SS) for x, y in pts], fill=fill, outline=outline, width=width * SS)


def ln(d, pts, fill, width):
    d.line([(x * SS, y * SS) for x, y in pts], fill=fill, width=width * SS, joint="curve")


def glow(n, color, core=0.25):
    """Soft glowing orb (projectiles, Echo halo)."""
    img = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    px = img.load()
    for y in range(n):
        for x in range(n):
            d = math.hypot((x + 0.5 - n / 2) / (n / 2), (y + 0.5 - n / 2) / (n / 2))
            a = max(0.0, 1.0 - d) ** 1.6
            w = max(0.0, 1.0 - d / core) if d < core else 0.0
            c = tuple(int(color[i] + (255 - color[i]) * w) for i in range(3))
            px[x, y] = c + (int(255 * min(1.0, a * 1.6 + w)),)
    return img


# ---- characters
def wolf():
    img, d = cv(128)
    fur = (92, 96, 112, 255)
    pg(d, [(14, 70), (4, 52), (22, 62)], sh(fur, 0.8), OUTLINE, 2)              # tail
    el(d, 62, 76, 44, 22, fur, OUTLINE, 3)                                         # body
    for x in (30, 46, 74, 90):
        rc(d, x, 86, x + 9, 120, sh(fur, 0.85), r=3, outline=OUTLINE, width=2)    # legs
    pg(d, [(88, 58), (122, 66), (116, 82), (92, 86)], fur, OUTLINE, 3)            # head
    pg(d, [(92, 60), (98, 40), (106, 60)], sh(fur, 0.9), OUTLINE, 2)              # ears
    pg(d, [(104, 62), (110, 44), (116, 64)], sh(fur, 0.9), OUTLINE, 2)
    el(d, 110, 68, 3, 3, (255, 210, 60, 255))                                      # eye
    pg(d, [(116, 78), (121, 78), (118, 84)], (240, 240, 240, 255))                # fang
    ln(d, [(36, 66), (84, 62)], sh(fur, 1.25), 3)                                  # back highlight
    put(img, "wolf")


def mage():
    img, d = cv(128)
    robe = (78, 46, 120, 255)
    pg(d, [(40, 52), (88, 52), (104, 124), (24, 124)], robe, OUTLINE, 3)           # robe
    pg(d, [(64, 52), (72, 124), (56, 124)], sh(robe, 1.3))
    pg(d, [(36, 58), (64, 4), (92, 58)], sh(robe, 0.85), OUTLINE, 3)              # hood
    el(d, 64, 44, 15, 13, (20, 14, 30, 255))                                       # dark face
    el(d, 58, 44, 3, 3, (180, 120, 255, 255))
    el(d, 70, 44, 3, 3, (180, 120, 255, 255))
    ln(d, [(100, 30), (100, 122)], (110, 80, 50, 255), 4)                          # staff
    el(d, 100, 26, 9, 9, (190, 120, 255, 255), OUTLINE, 2)
    el(d, 97, 23, 3, 3, (240, 220, 255, 255))
    ln(d, [(84, 74), (100, 70)], sh(robe, 0.9), 6)                                 # arm
    put(img, "mage")


def guardian():
    img, d = cv(256)
    armor = (60, 58, 74, 255)
    gold = (226, 170, 70, 255)
    rc(d, 70, 186, 112, 250, sh(armor, 0.85), r=10, outline=OUTLINE, width=4)     # legs
    rc(d, 144, 186, 186, 250, sh(armor, 0.85), r=10, outline=OUTLINE, width=4)
    pg(d, [(50, 90), (206, 90), (190, 196), (66, 196)], armor, OUTLINE, 5)        # torso
    pg(d, [(16, 96), (58, 86), (66, 170), (20, 176)], sh(armor, 0.9), OUTLINE, 4)  # shoulders / arms
    pg(d, [(240, 96), (198, 86), (190, 170), (236, 176)], sh(armor, 0.9), OUTLINE, 4)
    el(d, 128, 140, 22, 22, (255, 140, 60, 255), OUTLINE, 3)                      # ember core
    el(d, 128, 140, 11, 11, (255, 230, 160, 255))
    rc(d, 92, 26, 164, 92, sh(armor, 1.15), r=16, outline=OUTLINE, width=5)       # helm
    pg(d, [(92, 40), (70, 6), (104, 30)], gold, OUTLINE, 3)                       # horns
    pg(d, [(164, 40), (186, 6), (152, 30)], gold, OUTLINE, 3)
    rc(d, 104, 54, 152, 66, (30, 10, 10, 255), r=4)                               # visor
    el(d, 116, 60, 6, 4, (255, 90, 50, 255))
    el(d, 140, 60, 6, 4, (255, 90, 50, 255))
    for y in (110, 130, 170):
        ln(d, [(70, y), (186, y)], gold, 3)
    ln(d, [(232, 60), (232, 236)], (200, 200, 215, 255), 8)                       # great sword
    rc(d, 214, 168, 250, 178, gold, r=3, outline=OUTLINE, width=2)
    put(img, "guardian")


def villager(name, robe, hair, extra):
    img, d = cv(128)
    skin = (238, 196, 160, 255)
    pg(d, [(42, 60), (86, 60), (96, 122), (32, 122)], robe, OUTLINE, 3)            # clothes
    rc(d, 40, 60, 88, 70, sh(robe, 0.8), r=3)
    el(d, 64, 40, 20, 21, skin, OUTLINE, 3)                                        # head
    el(d, 57, 42, 2.5, 3, OUTLINE)
    el(d, 71, 42, 2.5, 3, OUTLINE)
    ln(d, [(59, 51), (69, 51)], (160, 90, 80, 255), 2)
    extra(d, hair, robe)
    put(img, name)


def elder_extra(d, hair, robe):  # Maëlle: white hair bun, shawl, walking stick
    el(d, 64, 22, 22, 10, hair, OUTLINE, 2)
    el(d, 64, 12, 9, 8, hair, OUTLINE, 2)
    pg(d, [(40, 62), (88, 62), (64, 86)], (140, 60, 70, 255), OUTLINE, 2)
    ln(d, [(98, 62), (102, 124)], (120, 80, 45, 255), 4)
    el(d, 98, 60, 5, 5, (120, 80, 45, 255), OUTLINE, 1)


def smith_extra(d, hair, robe):  # Bram: beard, apron, hammer
    pg(d, [(46, 46), (82, 46), (76, 66), (52, 66)], hair, OUTLINE, 2)
    el(d, 64, 22, 20, 9, hair, OUTLINE, 2)
    rc(d, 48, 72, 80, 120, (110, 75, 45, 255), r=4, outline=OUTLINE, width=2)
    ln(d, [(100, 70), (100, 112)], (120, 80, 45, 255), 4)
    rc(d, 90, 60, 112, 74, (150, 150, 165, 255), r=2, outline=OUTLINE, width=2)


def merchant_extra(d, hair, robe):  # Lio: wide hat, bag of potions
    el(d, 64, 22, 34, 7, (200, 160, 70, 255), OUTLINE, 2)
    rc(d, 50, 6, 78, 22, (200, 160, 70, 255), r=4, outline=OUTLINE, width=2)
    rc(d, 82, 86, 108, 112, (150, 100, 60, 255), r=5, outline=OUTLINE, width=2)
    el(d, 92, 84, 5, 6, (230, 70, 80, 255), OUTLINE, 1)
    el(d, 102, 84, 5, 6, (80, 140, 240, 255), OUTLINE, 1)


# ---- items and props
def herb():
    img, d = cv(64)
    stem = (70, 140, 80, 255)
    for a in (-0.5, 0, 0.5):
        x = 32 + math.sin(a) * 20
        ln(d, [(32, 60), (x, 26)], stem, 3)
        el(d, x, 24, 7, 4, (120, 200, 140, 255), OUTLINE, 1)
    el(d, 32, 16, 7, 7, (210, 230, 255, 255), OUTLINE, 2)
    el(d, 32, 16, 3, 3, (255, 255, 255, 255))
    put(img, "herb")


def shard():
    img, d = cv(64)
    c = (120, 190, 255, 255)
    pg(d, [(32, 2), (46, 24), (40, 62), (24, 62), (18, 24)], c, OUTLINE, 3)
    pg(d, [(32, 2), (38, 24), (34, 62), (26, 62), (26, 24)], sh(c, 1.2))
    el(d, 27, 16, 3, 5, (240, 250, 255, 220))
    put(img, "shard")


def echo():
    halo = glow(96, (255, 200, 120), 0.18)
    img, d = cv(96)
    el(d, 48, 48, 18, 18, (255, 220, 150, 255), OUTLINE, 2)
    el(d, 48, 48, 10, 10, (255, 250, 230, 255))
    for k in range(4):
        a = k * math.pi / 2 + 0.4
        ln(d, [(48 + math.cos(a) * 22, 48 + math.sin(a) * 22), (48 + math.cos(a) * 34, 48 + math.sin(a) * 34)], (255, 230, 170, 255), 3)
    small = img.resize((96, 96), Image.LANCZOS)
    halo.alpha_composite(small)
    halo.save(os.path.join(OUT, "echo.png"), optimize=True)
    print("echo.png")


def projectile(name, color):
    glow(64, color, 0.3).save(os.path.join(OUT, name + ".png"), optimize=True)
    print(name + ".png")


def shrine():
    img, d = cv(128)
    stone = (150, 150, 165, 255)
    rc(d, 22, 104, 106, 124, sh(stone, 0.8), r=4, outline=OUTLINE, width=3)       # base
    pg(d, [(40, 104), (46, 20), (64, 6), (82, 20), (88, 104)], stone, OUTLINE, 3) # standing stone
    pg(d, [(64, 6), (82, 20), (88, 104), (66, 104)], sh(stone, 0.85))
    for p in ([(64, 34), (64, 78)], [(52, 50), (76, 50)], [(54, 66), (74, 66)]):
        ln(d, p, (120, 220, 255, 255), 3)                                         # glowing rune
    el(d, 64, 56, 6, 6, (200, 245, 255, 255))
    put(img, "shrine")


def well():
    img, d = cv(128)
    stone = (140, 130, 120, 255)
    wood = (120, 80, 45, 255)
    rc(d, 18, 64, 110, 120, stone, r=10, outline=OUTLINE, width=3)
    el(d, 64, 66, 46, 12, sh(stone, 0.6), OUTLINE, 3)
    el(d, 64, 66, 36, 8, (40, 70, 110, 255))
    for x in (22, 98):
        rc(d, x, 14, x + 8, 66, wood, r=2, outline=OUTLINE, width=2)
    pg(d, [(10, 22), (64, 2), (118, 22), (110, 26), (64, 10), (18, 26)], (150, 60, 50, 255), OUTLINE, 3)
    ln(d, [(64, 22), (64, 52)], (90, 70, 50, 255), 2)
    rc(d, 56, 50, 72, 62, wood, r=2, outline=OUTLINE, width=2)
    for i, y in enumerate((80, 96)):
        ln(d, [(22, y), (106, y)], sh(stone, 0.8), 2)
    put(img, "well")


def icon_mana():
    img, d = cv(64)
    c = (80, 150, 255, 255)
    pg(d, [(32, 4), (50, 34), (14, 34)], c)
    el(d, 32, 40, 18, 18, c, OUTLINE, 3)
    pg(d, [(32, 4), (50, 34), (14, 34)], c, OUTLINE, 3)
    el(d, 32, 40, 15, 15, c)
    el(d, 26, 36, 4, 6, (220, 235, 255, 230))
    put(img, "icon_mana")


def icon_quest():
    img, d = cv(64)
    paper = (240, 225, 185, 255)
    rc(d, 12, 10, 52, 54, paper, r=4, outline=OUTLINE, width=3)
    for y in (20, 28, 36, 44):
        ln(d, [(18, y), (46, y)], (150, 120, 80, 255), 2)
    el(d, 46, 48, 8, 8, (200, 50, 50, 255), OUTLINE, 2)
    put(img, "icon_quest")


def icon_xp():
    img, d = cv(64)
    pts = []
    for k in range(10):
        r = 28 if k % 2 == 0 else 12
        a = -math.pi / 2 + k * math.pi / 5
        pts.append((32 + math.cos(a) * r, 33 + math.sin(a) * r))
    pg(d, pts, (255, 220, 90, 255), OUTLINE, 3)
    put(img, "icon_xp")


def icon_armor():
    img, d = cv(64)
    c = (150, 160, 180, 255)
    pg(d, [(32, 6), (54, 14), (50, 40), (32, 58), (14, 40), (10, 14)], c, OUTLINE, 3)
    pg(d, [(32, 6), (54, 14), (50, 40), (32, 58)], sh(c, 1.15))
    put(img, "icon_armor")


# ---- audio
def write(name, samples):
    peak = max(1e-9, max(abs(v) for v in samples))
    gain = min(1.0, 0.9 / peak)
    with wave.open(os.path.join(AUDIO, name), "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(b"".join(struct.pack("<h", int(max(-1.0, min(1.0, v * gain)) * 32767)) for v in samples))
    print(f"{name}: {len(samples) / RATE:.2f} s")


def magic():  # bolt cast: rising shimmer with a soft whoosh
    rnd = random.Random(7)
    out = []
    n = int(0.45 * RATE)
    low = 0.0
    for i in range(n):
        t = i / RATE
        f = 600 + 1400 * t / 0.45
        low += 0.2 * (rnd.uniform(-1, 1) - low)
        env = min(1.0, t / 0.02) * math.exp(-t / 0.18)
        out.append(env * (0.5 * math.sin(2 * math.pi * f * t) + 0.3 * math.sin(2 * math.pi * f * 1.5 * t) + 0.4 * low))
    return out


def levelup():  # bright rising arpeggio
    notes = [72, 76, 79, 84, 88]
    out = [0.0] * int(1.2 * RATE)
    for k, m in enumerate(notes):
        f = 440 * 2 ** ((m - 69) / 12)
        start = int(k * 0.09 * RATE)
        for j in range(int(0.7 * RATE)):
            if start + j >= len(out):
                break
            t = j / RATE
            out[start + j] += 0.3 * (math.sin(2 * math.pi * f * t) + 0.35 * math.sin(4 * math.pi * f * t)) * math.exp(-t / 0.25)
    return out


def village_music():
    # 24 s loop, warm G major folk: pad, plucked melody, gentle bass.
    chords = [(55, 59, 62), (52, 55, 59), (48, 52, 55), (50, 54, 57), (55, 59, 62), (48, 52, 55), (50, 54, 57), (55, 59, 62)]
    melody = [74, 71, 74, 76, 74, 71, 69, 71, 72, 71, 67, 69, 71, 74, 76, 79, 78, 76, 74, 71, 69, 71, 74, 74]
    bar, total = 3.0, 24.0
    n = int(total * RATE)
    out = [0.0] * n
    for i in range(n):
        t = i / RATE
        c = chords[int(t // bar) % len(chords)]
        local = t % bar
        fade = min(1.0, local / 0.5, (bar - local) / 0.5)
        v = sum(math.sin(2 * math.pi * 440 * 2 ** ((m - 69) / 12) * t) for m in c)
        out[i] += 0.045 * v * (0.6 + 0.4 * fade)
        root = 440 * 2 ** ((c[0] - 12 - 69) / 12)
        out[i] += 0.08 * math.sin(2 * math.pi * root * t) * (0.5 + 0.5 * math.cos(2 * math.pi * local / bar))
    step = total / len(melody)
    for k, m in enumerate(melody):
        f = 440 * 2 ** ((m - 69) / 12)
        start = int(k * step * RATE)
        for j in range(int(0.8 * RATE)):
            idx = (start + j) % n
            t = j / RATE
            out[idx] += 0.14 * (math.sin(2 * math.pi * f * t) + 0.3 * math.sin(4 * math.pi * f * t)) * math.exp(-t / 0.3)
    return out


if __name__ == "__main__":
    os.makedirs(OUT, exist_ok=True)
    wolf()
    mage()
    guardian()
    villager("elder", (90, 110, 150, 255), (235, 235, 240, 255), elder_extra)
    villager("smith", (150, 70, 50, 255), (130, 75, 40, 255), smith_extra)
    villager("merchant", (60, 130, 90, 255), (90, 60, 40, 255), merchant_extra)
    herb()
    shard()
    echo()
    projectile("bolt", (90, 170, 255))
    projectile("orb", (170, 80, 255))
    shrine()
    well()
    icon_mana()
    icon_quest()
    icon_xp()
    icon_armor()
    write("magic.wav", magic())
    write("levelup.wav", levelup())
    write("ombre_village.wav", village_music())
