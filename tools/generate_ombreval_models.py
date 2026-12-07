#!/usr/bin/env python3
"""Generates the original 3D models of "Les Échos d'Ombreval" (AGR ENGINE), built procedurally here
(no third-party assets) in the chunky cartoon style of the other templates.

  * Skinned humanoids sharing the duel skeleton (Hips, Spine, Head, ArmL, ArmR, LegL, LegR), clips
    "Idle", "Walk", "Attack": hero, elder, smith, merchant, skeleton (archer), mage, golem (brute),
    guardian (boss). One mesh "Skin". One .agrctrl each (speed blend Idle / Walk, attack trigger).
  * Skinned animals with their own skeletons: wolf (trot, lunge), bat (wing flaps).
  * Rigid models: slime, trees, bushes, rocks, crystals, roof, well, shrine, campfire, pot, chest
    (base + hinged lid), sign, spikes, plate, coin, potion, herb, shard, echo, boulder, arrow, bolt, orb.

Model faces +Z, Y up, feet at y = 0. glTF 2.0 binary, material factors only. Deterministic.

    python3 tools/generate_ombreval_models.py
"""
import json
import math
import os
import random
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import generate_duel_art as D  # noqa: E402  (mesh builder, glTF writer, shared skeleton and clips)
from generate_duel_art import Mesh, add, sub, mul, rot_matrix, euler, lumpy, write_glb, JOINTS, joint_pos, local_translation  # noqa: E402

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "editor", "resources", "templates", "assets", "games", "ombre", "models")
os.makedirs(OUT, exist_ok=True)
URI = "assets://games/ombre/models/"
HIPS, SPINE, HEAD, ARML, ARMR, LEGL, LEGR = range(7)

SKIN, DARK, WHITE = (1.0, 0.80, 0.64), (0.13, 0.09, 0.14), (1.0, 1.0, 1.0)
STEEL, GOLD, LEATHER, WOOD = (0.78, 0.82, 0.88), (1.0, 0.78, 0.22), (0.45, 0.28, 0.16), (0.62, 0.40, 0.20)


class Palette:
    """Materials by name: index on first use."""

    def __init__(self):
        self.items = []
        self.index = {}

    def __call__(self, name, color=None, rough=0.7):
        if name not in self.index:
            self.index[name] = len(self.items)
            self.items.append((name, color or WHITE, rough))
        return self.index[name]


def face(m, P, hc, r, eye_dx=0.10, eye_y=0.0, size=1.0, eye="Eye", glow=False):
    for sx in (-1, 1):
        ex, ey = hc[0] + sx * eye_dx * r / 0.27, hc[1] + eye_y
        ez = hc[2] + math.sqrt(max(r * r - (ex - hc[0]) ** 2 - eye_y ** 2, 0.0)) - 0.015
        m.blob((ex, ey, ez), (0.045 * size, 0.065 * size, 0.03), P(eye, DARK, 0.4), HEAD)
        if not glow:
            m.blob((ex + 0.015 * size, ey + 0.025 * size, ez + 0.022), (0.016 * size,) * 3, P("Glint", WHITE, 0.3), HEAD, rows=6, cols=8)


def limbs(m, P, arm, hand, leg, boot, thick=1.0, hand_r=0.085, arm_thick=None):
    at = arm_thick or thick
    for j, sx in ((ARML, 1), (ARMR, -1)):
        s = joint_pos(j)
        m.blob((s[0] + sx * 0.02, s[1] - 0.15, s[2]), (0.085 * at, 0.19, 0.085 * at), P(*arm), j)
        m.blob((s[0] + sx * 0.03, s[1] - 0.36, s[2] + 0.02), (hand_r,) * 3, P(*hand), j)
    for j in (LEGL, LEGR):
        p = joint_pos(j)
        m.blob((p[0], p[1] - 0.20, p[2]), (0.09 * thick, 0.2, 0.09 * thick), P(*leg), j)
        m.blob((p[0], 0.08, p[2] + 0.04), (0.11 * thick, 0.09, 0.15 * thick), P(*boot), j)


def hand_r(): return add(joint_pos(ARMR), (-0.03, -0.36, 0.02))
def hand_l(): return add(joint_pos(ARML), (0.03, -0.34, 0.02))


def humanoid(kind):
    m, P = Mesh(), Palette()
    hc, hr = (0.0, 1.17, 0.02), 0.27
    if kind == "hero":
        limbs(m, P, ("Tunic", (0.22, 0.42, 0.85), 0.7), ("Skin", SKIN), ("Pants", (0.30, 0.25, 0.32), 0.8), ("Boot", LEATHER))
        m.blob((0, 0.70, 0), (0.27, 0.27, 0.21), P("Tunic"), SPINE, power=0.55)
        m.blob((0, 0.51, 0), (0.28, 0.05, 0.22), P("Belt", LEATHER), HIPS, power=0.6)
        m.blob((0, 0.51, 0.215), (0.06, 0.045, 0.02), P("Gold", GOLD, 0.35), HIPS, power=0.6)
        m.blob((0, 0.93, 0.02), (0.24, 0.07, 0.2), P("Scarf", (1.0, 0.55, 0.15), 0.7), SPINE)              # scarf
        m.blob((0.1, 0.85, -0.17), (0.06, 0.16, 0.03), P("Scarf"), SPINE, rot=rot_matrix((0, 0, 1), 0.3))  # scarf tail
        m.blob(hc, (hr,) * 3, P("Skin"), HEAD)
        face(m, P, hc, hr, eye_y=-0.01)
        m.blob((0, 1.28, -0.03), (0.29, 0.19, 0.29), P("Hair", (0.45, 0.26, 0.12), 0.8), HEAD)                # hair
        m.blob((0.12, 1.36, 0.14), (0.12, 0.07, 0.1), P("Hair"), HEAD, rot=rot_matrix((0, 0, 1), -0.4))      # fringe
        h = hand_r()
        m.blob(add(h, (0, 0.06, 0.07)), (0.13, 0.025, 0.04), P("Gold"), ARMR, power=0.6)
        m.blob(add(h, (0, 0.40, 0.07)), (0.045, 0.34, 0.016), P("Steel", STEEL, 0.25), ARMR, power=0.7)
        hl = hand_l()
        m.blob(add(hl, (0.06, 0.0, 0.10)), (0.21, 0.21, 0.04), P("Wood", WOOD), ARML)
        m.blob(add(hl, (0.06, 0.0, 0.13)), (0.06, 0.06, 0.03), P("Steel"), ARML)
    elif kind == "elder":
        limbs(m, P, ("Robe", (0.62, 0.55, 0.85), 0.8), ("Skin", SKIN), ("Robe",), ("Boot", (0.35, 0.25, 0.3)))
        m.lathe([(0.30, 0.0), (0.32, 0.1), (0.27, 0.45), (0.2, 0.75), (0.0, 0.8)], (0, 0.05, 0), P("Robe"), HIPS)     # long dress
        m.blob((0, 0.72, 0), (0.24, 0.26, 0.2), P("Robe"), SPINE, power=0.6)
        m.blob((0, 0.88, 0.05), (0.2, 0.12, 0.17), P("Shawl", (0.85, 0.3, 0.3), 0.8), SPINE)
        m.blob(hc, (hr,) * 3, P("Skin"), HEAD)
        face(m, P, hc, hr, eye_y=-0.02, size=0.85)
        m.blob((0, 1.27, -0.05), (0.28, 0.17, 0.28), P("Hair", (0.92, 0.92, 0.95), 0.8), HEAD)
        m.blob((0, 1.43, -0.12), (0.12, 0.11, 0.12), P("Hair"), HEAD)                                         # bun
        h = hand_r()
        m.tube(lambda t: (h[0], h[1] - 0.45 + 1.05 * t, h[2] + 0.06), 0.03, P("Wood", WOOD), ARMR, rows=4)
        m.blob((h[0], h[1] + 0.62, h[2] + 0.06), (0.07,) * 3, P("Gem", (0.5, 0.85, 1.0), 0.2), ARMR)
    elif kind == "smith":
        limbs(m, P, ("Skin", SKIN), ("Skin",), ("Pants", (0.3, 0.27, 0.25), 0.8), ("Boot", (0.25, 0.18, 0.12)), thick=1.25, hand_r=0.11)
        m.blob((0, 0.68, 0.02), (0.33, 0.32, 0.28), P("Shirt", (0.75, 0.68, 0.55), 0.8), SPINE, power=0.8)
        m.blob((0, 0.62, 0.12), (0.28, 0.3, 0.2), P("Apron", (0.38, 0.24, 0.14), 0.8), SPINE, power=0.7)
        m.blob(hc, (hr,) * 3, P("Skin"), HEAD)
        face(m, P, hc, hr, eye_y=0.02, size=0.85)
        m.blob((0, 1.02, 0.12), (0.22, 0.2, 0.15), P("Beard", (0.6, 0.3, 0.12), 0.9), HEAD)                  # beard
        m.blob((0, 1.13, 0.25), (0.06, 0.05, 0.05), P("Skin"), HEAD)                                           # nose
        h = hand_r()
        m.tube(lambda t: (h[0], h[1] - 0.05 + 0.5 * t, h[2] + 0.07), 0.025, P("Wood", WOOD), ARMR, rows=4)
        m.blob((h[0], h[1] + 0.48, h[2] + 0.07), (0.12, 0.07, 0.07), P("Iron", (0.35, 0.35, 0.4), 0.4), ARMR, power=0.5)
    elif kind == "merchant":
        limbs(m, P, ("Tunic", (0.3, 0.62, 0.35), 0.7), ("Skin", SKIN), ("Pants", (0.45, 0.35, 0.25), 0.8), ("Boot", LEATHER))
        m.blob((0, 0.68, 0), (0.27, 0.29, 0.22), P("Tunic"), SPINE, power=0.6)
        m.blob((0, 0.5, 0), (0.29, 0.08, 0.23), P("Belt", (0.85, 0.65, 0.3), 0.7), HIPS, power=0.6)
        m.blob(hc, (hr,) * 3, P("Skin"), HEAD)
        face(m, P, hc, hr, eye_y=-0.01)
        m.blob((0, 1.34, 0), (0.48, 0.04, 0.48), P("Straw", (0.95, 0.82, 0.45), 0.8), HEAD)                  # hat brim
        m.blob((0, 1.43, 0), (0.24, 0.12, 0.24), P("Straw"), HEAD)
        m.blob((0, 1.37, 0), (0.25, 0.03, 0.25), P("Band", (0.8, 0.25, 0.2), 0.7), HEAD)
        m.blob((-0.3, 0.55, 0.05), (0.13, 0.15, 0.09), P("Bag", (0.55, 0.38, 0.2), 0.8), HIPS)                # satchel
    elif kind == "skeleton":
        bone = ("Bone", (0.92, 0.9, 0.82), 0.6)
        limbs(m, P, bone, bone, bone, ("Boot", (0.35, 0.3, 0.28)), thick=0.55, hand_r=0.07)
        for k in range(4):  # ribs
            m.blob((0, 0.62 + k * 0.08, 0.02), (0.2 - k * 0.01, 0.025, 0.14), P(*bone), SPINE, power=0.8)
        m.blob((0, 0.7, -0.02), (0.04, 0.25, 0.04), P(*bone), SPINE)
        m.blob((0, 0.5, 0), (0.22, 0.12, 0.17), P("Rag", (0.45, 0.3, 0.32), 0.9), HIPS, power=0.7)
        m.blob(hc, (0.25, 0.25, 0.25), P(*bone), HEAD)
        m.blob(add(hc, (0, -0.15, 0.1)), (0.15, 0.08, 0.12), P(*bone), HEAD, power=0.7)                     # jaw
        face(m, P, hc, 0.25, eye_y=0.01, size=1.2, eye="Socket", glow=True)
        for sx in (-1, 1):
            m.blob((sx * 0.1, hc[1] + 0.01, hc[2] + 0.24), (0.02,) * 3, P("Glow", (1.0, 0.45, 0.2), 0.2), HEAD, rows=6, cols=8)
        hl = add(hand_l(), (0, 0, 0.04))
        m.tube(lambda t: (hl[0], hl[1] + 0.42 * math.sin((t - 0.5) * 2.4), hl[2] + 0.16 * math.cos((t - 0.5) * 2.4) - 0.04), 0.025, P("Wood", WOOD), ARML)
    elif kind == "mage":
        robe = ("Robe", (0.36, 0.2, 0.55), 0.7)
        limbs(m, P, robe, ("Hand", (0.55, 0.45, 0.65)), robe, robe)
        m.lathe([(0.32, 0.0), (0.33, 0.1), (0.25, 0.5), (0.2, 0.8), (0.0, 0.85)], (0, 0.03, 0), P(*robe), HIPS)
        m.blob((0, 0.75, 0), (0.25, 0.28, 0.21), P(*robe), SPINE, power=0.6)
        m.blob((0, 0.62, 0.17), (0.08, 0.3, 0.03), P("Trim", GOLD, 0.4), SPINE)
        m.blob((0, 1.2, -0.03), (0.3, 0.3, 0.3), P(*robe), HEAD)                                              # hood
        m.lathe([(0.2, 0.0), (0.1, 0.2), (0.0, 0.35)], (0, 1.38, -0.08), P(*robe), HEAD, rot=rot_matrix((1, 0, 0), -0.5))
        m.blob((0, 1.15, 0.13), (0.2, 0.2, 0.12), P("Shadow", (0.05, 0.03, 0.08), 0.9), HEAD)                # dark face
        for sx in (-1, 1):
            m.blob((sx * 0.07, 1.18, 0.25), (0.035, 0.025, 0.02), P("Glow", (0.9, 0.5, 1.0), 0.1), HEAD, rows=6, cols=8)
        h = hand_r()
        m.tube(lambda t: (h[0], h[1] - 0.4 + 1.0 * t, h[2] + 0.06), 0.028, P("Wood", (0.3, 0.2, 0.25)), ARMR, rows=4)
        m.blob((h[0], h[1] + 0.66, h[2] + 0.06), (0.1,) * 3, P("Orb", (0.85, 0.45, 1.0), 0.1), ARMR)
    elif kind == "golem":
        stone = ("Stone", (0.6, 0.58, 0.55), 0.9)
        limbs(m, P, stone, stone, stone, stone, thick=1.45, hand_r=0.17, arm_thick=1.6)
        lumpy(m, (0, 0.72, 0), (0.42, 0.36, 0.32), P(*stone), 3, 0.12)
        lumpy(m, (0, 1.12, 0.05), (0.24, 0.2, 0.22), P("StoneDark", (0.45, 0.43, 0.42), 0.9), 4, 0.15)
        for sx in (-1, 1):
            m.blob((sx * 0.09, 1.14, 0.25), (0.045, 0.03, 0.02), P("Glow", (1.0, 0.6, 0.2), 0.1), HEAD, rows=6, cols=8)
        m.blob((0, 0.75, 0.31), (0.08,) * 3, P("Moss", (0.4, 0.6, 0.3), 0.9), SPINE)
    elif kind == "guardian":
        armor = ("Armor", (0.25, 0.24, 0.3), 0.4)
        limbs(m, P, armor, armor, armor, armor, thick=1.4, hand_r=0.15, arm_thick=1.5)
        m.blob((0, 0.72, 0), (0.4, 0.34, 0.3), P(*armor), SPINE, power=0.55)
        for sx in (-1, 1):
            m.blob((sx * 0.38, 0.98, 0), (0.17, 0.12, 0.17), P(*armor), SPINE, power=0.6)                     # pauldrons
        m.blob((0, 0.75, 0.29), (0.12,) * 3, P("Core", (1.0, 0.55, 0.15), 0.1), SPINE)
        m.blob((0, 0.5, 0), (0.36, 0.08, 0.28), P("Gold", GOLD, 0.35), HIPS, power=0.6)
        m.blob((0, 1.18, 0.02), (0.24, 0.24, 0.24), P(*armor), HEAD, power=0.7)
        m.blob((0, 1.16, 0.2), (0.17, 0.05, 0.06), P("Visor", (0.05, 0.03, 0.05), 0.5), HEAD, power=0.6)
        for sx in (-1, 1):
            m.blob((sx * 0.07, 1.16, 0.25), (0.04, 0.02, 0.02), P("Glow", (1.0, 0.25, 0.15), 0.1), HEAD, rows=6, cols=8)
            m.lathe([(0.07, 0.0), (0.04, 0.18), (0.0, 0.3)], (sx * 0.2, 1.35, 0), P("Horn", (0.9, 0.85, 0.7), 0.5), HEAD,
                    rot=rot_matrix((0, 0, 1), -sx * 0.5))
        h = hand_r()
        m.blob(add(h, (0, 0.08, 0.08)), (0.2, 0.035, 0.06), P("Gold"), ARMR, power=0.6)
        m.blob(add(h, (0, 0.62, 0.08)), (0.07, 0.55, 0.02), P("Blade", (0.75, 0.78, 0.85), 0.25), ARMR, power=0.7)
    if kind == "golem":  # torso and head blobs were bound to joint 0: move them to the spine / head
        for i, p in enumerate(m.pos):
            if m.jnt[i][0] == 0:
                m.jnt[i] = (HEAD if p[1] > 1.0 else SPINE, 0, 0, 0)
    return m, P.items


def controller(name, clip_prefix, walk_speed):
    clip = URI + clip_prefix + ".glb#"
    return {
        "version": 1, "entry": "Locomotion",
        "parameters": [{"name": "speed", "type": "float", "default": 0.0}, {"name": "attack", "type": "trigger", "default": 0.0}],
        "states": [
            {"name": "Locomotion", "clip": "", "spriteClip": "", "speed": 1.0, "position": [0, 0],
             "blend": {"parameter": "speed", "motions": [{"clip": clip + "Idle", "threshold": 0.0}, {"clip": clip + "Walk", "threshold": walk_speed}]}},
            {"name": "Attack", "clip": clip + "Attack", "spriteClip": "", "speed": 1.6, "position": [240, 0]},
        ],
        "transitions": [
            {"from": "*", "to": "Attack", "conditions": [{"param": "attack", "op": "true", "value": 0.0}], "exitTime": -1.0, "duration": 0.04},
            {"from": "Attack", "to": "Locomotion", "conditions": [], "exitTime": 0.9, "duration": 0.12},
        ],
    }


def write_skinned(name, mesh, materials, joints, clips, walk_speed):
    """joints: [(name, parent, model-space position)]; clips: [(name, times, {joint: (path, values)})]."""
    nodes = [{"name": "Model", "children": [1, 2]}, {"name": "Skin", "mesh": 0, "skin": 0}]
    for j, (jn, parent, p) in enumerate(joints):
        node = {"name": jn, "translation": list(p if parent is None else sub(p, joints[parent][2]))}
        kids = [2 + k for k, (_, pp, _) in enumerate(joints) if pp == j]
        if kids:
            node["children"] = kids
        nodes.append(node)
    ibm = [[1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -p[0], -p[1], -p[2], 1] for _, _, p in joints]
    anims = [(cn, times, {2 + j: v for j, v in tracks.items()}) for cn, times, tracks in clips]
    write_glb(os.path.join(OUT, name + ".glb"), [("Skin", mesh, True)], materials, nodes,
              skins={"name": "Rig", "joints": [2 + j for j in range(len(joints))], "skeleton": 2}, animations=anims, ibm=ibm)
    with open(os.path.join(OUT, name + ".agrctrl"), "w") as f:
        json.dump(controller(name, name, walk_speed), f, indent=2)
        f.write("\n")


def sample(duration, keys, pose):
    times = [duration * i / keys for i in range(keys + 1)]
    tracks = {}
    for t in times:
        for j, (path, value) in pose(t / duration).items():
            tracks.setdefault(j, (path, []))[1].append(value)
    return times, tracks


# ----------------------------------------------------------------------------- animals
WOLF_JOINTS = [("Body", None, (0.0, 0.55, 0.0)), ("Head", 0, (0.0, 0.68, 0.42)), ("LegFL", 0, (0.14, 0.45, 0.28)),
               ("LegFR", 0, (-0.14, 0.45, 0.28)), ("LegBL", 0, (0.14, 0.45, -0.28)), ("LegBR", 0, (-0.14, 0.45, -0.28)),
               ("Tail", 0, (0.0, 0.62, -0.42))]


def wolf():
    m, P = Mesh(), Palette()
    fur, light = P("Fur", (0.48, 0.5, 0.58), 0.85), P("FurLight", (0.78, 0.8, 0.85), 0.85)
    m.blob((0, 0.58, 0), (0.24, 0.22, 0.45), fur, 0)
    m.blob((0, 0.52, 0.18), (0.18, 0.16, 0.2), light, 0)
    hc = (0, 0.74, 0.55)
    m.blob(hc, (0.17, 0.16, 0.18), fur, 1)
    m.blob(add(hc, (0, -0.05, 0.17)), (0.09, 0.07, 0.13), light, 1)                       # snout
    m.blob(add(hc, (0, -0.02, 0.3)), (0.04, 0.035, 0.03), P("Nose", DARK, 0.4), 1)
    for sx in (-1, 1):
        m.lathe([(0.06, 0.0), (0.0, 0.14)], add(hc, (sx * 0.1, 0.12, -0.04)), fur, 1, cols=8)  # ears
        m.blob(add(hc, (sx * 0.08, 0.04, 0.14)), (0.03, 0.025, 0.02), P("Eye", (1.0, 0.8, 0.2), 0.2), 1, rows=6, cols=8)
    for j, (_, _, p) in enumerate(WOLF_JOINTS[2:6], start=2):
        m.blob((p[0], 0.25, p[2]), (0.06, 0.24, 0.07), fur, j)
        m.blob((p[0], 0.04, p[2] + 0.03), (0.07, 0.04, 0.09), light, j)
    m.tube(lambda t: (0, 0.62 + 0.1 * math.sin(t * 2), -0.42 - 0.35 * t), 0.06, fur, 6, rows=6)
    m.blob((0, 0.7, -0.78), (0.07, 0.07, 0.08), light, 6)

    def rest(j): return sub(WOLF_JOINTS[j][2], WOLF_JOINTS[0][2]) if j else WOLF_JOINTS[0][2]

    def idle(p):
        ph = 2 * math.pi * p
        return {0: ("translation", add(rest(0), (0, 0.01 * math.sin(ph), 0))), 1: ("rotation", euler(x=0.05 * math.sin(ph))),
                6: ("rotation", euler(y=0.4 * math.sin(ph * 2)))}

    def walk(p):
        s = math.sin(2 * math.pi * p)
        return {0: ("translation", add(rest(0), (0, 0.04 * abs(s), 0))), 2: ("rotation", euler(x=0.7 * s)), 5: ("rotation", euler(x=0.7 * s)),
                3: ("rotation", euler(x=-0.7 * s)), 4: ("rotation", euler(x=-0.7 * s)), 6: ("rotation", euler(x=0.3, y=0.3 * s)),
                1: ("rotation", euler(x=0.05 * s))}

    def attack(p):
        k = math.sin(min(p / 0.5, 1) * math.pi)
        return {0: ("translation", add(rest(0), (0, 0.08 * k, 0.15 * k))), 1: ("rotation", euler(x=-0.4 * k)),
                2: ("rotation", euler(x=-0.9 * k)), 3: ("rotation", euler(x=-0.9 * k)), 4: ("rotation", euler(x=0.6 * k)),
                5: ("rotation", euler(x=0.6 * k))}
    clips = [("Idle",) + sample(1.6, 16, idle), ("Walk",) + sample(0.5, 12, walk), ("Attack",) + sample(0.5, 10, attack)]
    write_skinned("wolf", m, P.items, WOLF_JOINTS, clips, 4.0)


BAT_JOINTS = [("Body", None, (0.0, 0.0, 0.0)), ("WingL", 0, (0.12, 0.05, 0.0)), ("WingR", 0, (-0.12, 0.05, 0.0))]


def bat():
    m, P = Mesh(), Palette()
    fur, wing = P("Fur", (0.35, 0.25, 0.45), 0.8), P("Wing", (0.55, 0.38, 0.7), 0.8)
    m.blob((0, 0, 0), (0.17, 0.19, 0.16), fur, 0)
    for sx in (-1, 1):
        m.lathe([(0.05, 0.0), (0.0, 0.14)], (sx * 0.09, 0.15, 0), fur, 0, cols=8)
        m.blob((sx * 0.06, 0.04, 0.14), (0.035, 0.035, 0.02), P("Eye", (1.0, 0.85, 0.3), 0.2), 0, rows=6, cols=8)
        m.blob((sx * 0.38, 0.06, -0.02), (0.28, 0.03, 0.17), wing, 1 if sx > 0 else 2, power=0.7)
        m.blob((sx * 0.55, 0.06, 0.06), (0.1, 0.03, 0.08), wing, 1 if sx > 0 else 2)
    m.blob((0, -0.06, 0.15), (0.05, 0.02, 0.02), P("Fang", WHITE, 0.3), 0, rows=6, cols=8)

    def flap(speed):
        def pose(p):
            a = 0.75 * math.sin(2 * math.pi * p)
            return {0: ("translation", (0, 0.05 * math.cos(2 * math.pi * p), 0)), 1: ("rotation", euler(z=a)), 2: ("rotation", euler(z=-a))}
        return sample(speed, 8, pose)
    clips = [("Idle",) + flap(0.35), ("Walk",) + flap(0.22), ("Attack",) + flap(0.15)]
    write_skinned("bat", m, P.items, BAT_JOINTS, clips, 3.0)


# ----------------------------------------------------------------------------- rigid models
def write_rigid(name, build, parts=None):
    """parts: list of names (one mesh each, built by build(meshes_dict, P)); default one mesh "Skin"."""
    parts = parts or ["Skin"]
    meshes = {p: Mesh() for p in parts}
    P = Palette()
    build(meshes, P)
    nodes = [{"name": "Model", "children": list(range(1, len(parts) + 1))}] + [{"name": p, "mesh": i} for i, p in enumerate(parts)]
    write_glb(os.path.join(OUT, name + ".glb"), [(p, meshes[p], False) for p in parts], P.items, nodes)


def box(m, center, size, material, rot=None):
    """Rounded box (superellipsoid)."""
    m.blob(center, (size[0] / 2, size[1] / 2, size[2] / 2), material, power=0.25, rot=rot, rows=8, cols=12)


def prism(m, w, h, d, material):
    """Gable roof: ridge along X, eaves at y = 0, apex at y = h, faces outward with flat normals."""
    hw, hd = w / 2, d / 2
    quads = [((-hw, 0, hd), (hw, 0, hd), (hw, h, 0), (-hw, h, 0)), ((hw, 0, -hd), (-hw, 0, -hd), (-hw, h, 0), (hw, h, 0)),
             ((-hw, 0, -hd), (hw, 0, -hd), (hw, 0, hd), (-hw, 0, hd))]
    tris = [((hw, 0, hd), (hw, 0, -hd), (hw, h, 0)), ((-hw, 0, -hd), (-hw, 0, hd), (-hw, h, 0))]
    out = m.idx.setdefault(material, [])

    def emit(pts):
        n = D.norm(D.cross(sub(pts[1], pts[0]), sub(pts[2], pts[0])))
        base = len(m.pos)
        for p in pts:
            m.pos.append(p)
            m.nrm.append(n)
            m.uv.append((0, 0))
            m.jnt.append((0, 0, 0, 0))
            m.wgt.append((1.0, 0, 0, 0))
        return base
    for q in quads:
        b = emit(q)
        out += [b, b + 1, b + 2, b, b + 2, b + 3]
    for t in tris:
        b = emit(t)
        out += [b, b + 1, b + 2]


def props():
    LEAF, LEAF2, BARK = (0.36, 0.72, 0.26), (0.52, 0.84, 0.32), (0.52, 0.34, 0.20)

    def tree(M, P):
        m = M["Skin"]
        m.lathe([(0.2, 0.0), (0.15, 0.6), (0.12, 1.4), (0.0, 1.45)], (0, 0, 0), P("Bark", BARK, 0.8), cols=12)
        lumpy(m, (0, 2.0, 0), (1.0, 0.85, 1.0), P("Leaf", LEAF), 1, 0.10)
        lumpy(m, (0.45, 2.55, 0.15), (0.65, 0.6, 0.65), P("Leaf2", LEAF2), 2, 0.10)
        lumpy(m, (-0.4, 2.45, -0.25), (0.6, 0.55, 0.6), P("Leaf"), 3, 0.10)

    def pine(M, P):
        m = M["Skin"]
        m.lathe([(0.15, 0.0), (0.12, 0.7), (0.0, 0.75)], (0, 0, 0), P("Bark", BARK, 0.8), cols=12)
        for y, r, h in [(0.5, 1.0, 1.1), (1.2, 0.8, 1.0), (1.85, 0.56, 0.9)]:
            m.lathe([(r * 0.7, 0.0), (r, 0.12), (r * 0.55, h * 0.55), (0.0, h)], (0, y, 0), P("Pine", (0.2, 0.5, 0.34)), cols=18)

    def bush(M, P):
        m = M["Skin"]
        for k, (x, z, r) in enumerate([(0, 0, 0.5), (0.45, 0.15, 0.38), (-0.4, 0.1, 0.36), (0.05, -0.38, 0.34)]):
            lumpy(m, (x, r * 0.8, z), (r, r * 0.85, r), P("Leaf" if k % 2 == 0 else "Leaf2", LEAF if k % 2 == 0 else LEAF2), 20 + k, 0.1)
        for k in range(5):
            a = k * 1.3
            m.blob((math.cos(a) * 0.35, 0.8, math.sin(a) * 0.3), (0.06,) * 3, P("Berry", (0.9, 0.2, 0.25), 0.5), rows=6, cols=8)

    def rock(M, P):
        m = M["Skin"]
        lumpy(m, (0, 0.3, 0), (0.75, 0.55, 0.6), P("Rock", (0.62, 0.6, 0.62), 0.9), 11, 0.18, flat_bottom=True)
        lumpy(m, (0.55, 0.18, 0.35), (0.38, 0.3, 0.34), P("RockDark", (0.48, 0.46, 0.5), 0.9), 12, 0.2, flat_bottom=True)

    def crystal(M, P):
        m = M["Skin"]
        lumpy(m, (0, 0.12, 0), (0.45, 0.2, 0.4), P("Rock", (0.4, 0.38, 0.42), 0.9), 5, 0.2, flat_bottom=True)
        for k, (x, z, h, tilt) in enumerate([(0, 0, 1.2, 0), (0.25, 0.1, 0.8, -0.4), (-0.22, 0.05, 0.9, 0.45), (0.05, -0.2, 0.7, 0.3)]):
            m.lathe([(0.0, 0.0), (0.12, 0.15), (0.12, h * 0.75), (0.0, h)], (x, 0.1, z), P("Crystal", (0.75, 0.55, 1.0), 0.15), cols=6,
                    rot=rot_matrix((1, 0, 1), tilt))

    def roof(M, P):  # unit gable roof scaled by the house
        prism(M["Skin"], 1.0, 1.0, 1.0, P("Tiles", (0.36, 0.11, 0.09), 0.9))

    def well(M, P):
        m = M["Skin"]
        stone = P("Stone", (0.68, 0.64, 0.6), 0.9)
        m.lathe([(0.85, 0.0), (0.85, 0.7), (0.95, 0.75), (0.95, 0.85), (0.7, 0.86), (0.7, 0.3), (0.0, 0.3)], (0, 0, 0), stone, cols=20)
        m.blob((0, 0.45, 0), (0.68, 0.02, 0.68), P("Water", (0.25, 0.5, 0.85), 0.1))
        wood = P("Wood", WOOD)
        for sx in (-1, 1):
            box(m, (sx * 0.8, 1.35, 0), (0.12, 1.3, 0.12), wood)
        m.tube(lambda t: (-0.8 + 1.6 * t, 1.6, 0), 0.05, wood, rows=4)
        prism_m = Mesh()
        prism(prism_m, 2.2, 0.55, 1.4, P("Tiles", (0.36, 0.11, 0.09), 0.9))
        for i, p in enumerate(prism_m.pos):
            m.pos.append(add(p, (0, 1.95, 0)))
            m.nrm.append(prism_m.nrm[i])
            m.uv.append((0, 0))
            m.jnt.append((0, 0, 0, 0))
            m.wgt.append((1.0, 0, 0, 0))
        base = len(m.pos) - len(prism_m.pos)
        for mat, tris in prism_m.idx.items():
            m.idx.setdefault(mat, []).extend(base + t for t in tris)
        box(m, (0, 1.1, 0), (0.25, 0.3, 0.25), P("Bucket", (0.5, 0.35, 0.2)))

    def shrine(M, P):
        m = M["Skin"]
        stone = P("Stone", (0.7, 0.72, 0.78), 0.8)
        box(m, (0, 0.15, 0), (1.3, 0.3, 1.3), stone)
        m.lathe([(0.32, 0.0), (0.28, 1.6), (0.0, 2.1)], (0, 0.3, 0), stone, cols=4, rot=rot_matrix((0, 1, 0), math.pi / 4))
        for y in (0.9, 1.4):
            m.blob((0, y, 0.24), (0.1, 0.1, 0.03), P("Rune", (0.4, 0.85, 1.0), 0.1), rows=6, cols=8)
        m.blob((0, 1.15, 0.25), (0.03, 0.3, 0.02), P("Rune"), rows=6, cols=8)

    def campfire(M, P):
        m = M["Skin"]
        for k in range(7):
            a = 2 * math.pi * k / 7
            lumpy(m, (math.cos(a) * 0.45, 0.08, math.sin(a) * 0.45), (0.13, 0.1, 0.13), P("Stone", (0.55, 0.52, 0.5), 0.9), 30 + k, 0.2)
        for k in range(3):
            a = math.pi * k / 3
            m.tube(lambda t, a=a: (math.cos(a) * (-0.35 + 0.7 * t), 0.12 + 0.12 * math.sin(t * math.pi), math.sin(a) * (-0.35 + 0.7 * t)), 0.06,
                   P("Wood", (0.4, 0.25, 0.15), 0.9), rows=4)
        m.lathe([(0.22, 0.0), (0.12, 0.25), (0.0, 0.5)], (0, 0.12, 0), P("Flame", (1.0, 0.6, 0.15), 0.1), cols=10)

    def pot(M, P):
        m = M["Skin"]
        m.lathe([(0.0, 0.0), (0.28, 0.02), (0.38, 0.3), (0.3, 0.6), (0.18, 0.7), (0.22, 0.78), (0.0, 0.78)], (0, 0, 0),
                P("Clay", (0.78, 0.45, 0.28), 0.8), cols=18)
        m.blob((0, 0.35, 0), (0.39, 0.04, 0.39), P("Band", (0.55, 0.3, 0.18), 0.8))

    def chest(M, P):
        wood, iron = P("Wood", (0.6, 0.38, 0.2), 0.8), P("Iron", (0.35, 0.33, 0.38), 0.4)
        b = M["Base"]
        box(b, (0, 0.28, 0), (1.0, 0.55, 0.65), wood)
        for x in (-0.38, 0.38):
            box(b, (x, 0.28, 0), (0.08, 0.57, 0.67), iron)
        box(b, (0, 0.45, 0.33), (0.14, 0.16, 0.04), P("Gold", GOLD, 0.3))
        lid = M["Lid"]  # hinge at the origin (back top edge of the base)
        lid.blob((0, 0.0, 0.325), (0.5, 0.18, 0.33), wood, rows=8, cols=12)
        for x in (-0.38, 0.38):
            lid.blob((x, 0.0, 0.325), (0.045, 0.19, 0.34), iron, rows=6, cols=10)

    def sign(M, P):
        m = M["Skin"]
        wood = P("Wood", (0.6, 0.4, 0.22), 0.8)
        box(m, (0, 0.55, 0), (0.12, 1.1, 0.12), wood)
        box(m, (0, 1.0, 0.05), (0.9, 0.5, 0.08), P("Board", (0.75, 0.55, 0.32), 0.8))
        for k in range(3):
            box(m, (0, 1.1 - k * 0.12, 0.1), (0.6 - k * 0.1, 0.03, 0.01), P("Ink", (0.3, 0.2, 0.12)))

    def spikes(M, P):
        m = M["Skin"]
        steel = P("Steel", (0.75, 0.77, 0.82), 0.3)
        for i in range(3):
            for j in range(3):
                m.lathe([(0.13, 0.0), (0.0, 0.9)], (-0.6 + i * 0.6, 0, -0.6 + j * 0.6), steel, cols=6)

    def plate(M, P):
        m = M["Skin"]
        m.lathe([(0.0, 0.0), (0.9, 0.0), (0.9, 0.06), (0.8, 0.1), (0.0, 0.1)], (0, 0, 0), P("Stone", WHITE, 0.6), cols=8)
        m.blob((0, 0.11, 0), (0.35, 0.02, 0.35), P("Rune", (0.9, 0.85, 1.0), 0.2), rows=6, cols=8)

    def coin(M, P):
        m = M["Skin"]
        m.lathe([(0.0, -0.04), (0.28, -0.04), (0.3, 0.0), (0.28, 0.04), (0.0, 0.04)], (0, 0, 0), P("Gold", GOLD, 0.25), cols=18,
                rot=rot_matrix((1, 0, 0), math.pi / 2))
        m.blob((0, 0, 0.045), (0.12, 0.12, 0.01), P("GoldLight", (1.0, 0.9, 0.5), 0.2), rows=6, cols=10)

    def potion(M, P):
        m = M["Skin"]
        m.lathe([(0.0, 0.0), (0.22, 0.02), (0.26, 0.2), (0.2, 0.38), (0.08, 0.42), (0.08, 0.55), (0.0, 0.55)], (0, 0, 0),
                P("Glass", (1.0, 0.3, 0.4), 0.1), cols=14)
        m.lathe([(0.09, 0.0), (0.1, 0.1), (0.0, 0.12)], (0, 0.52, 0), P("Cork", (0.7, 0.5, 0.3), 0.8), cols=10)

    def herb(M, P):
        m = M["Skin"]
        stem = P("Stem", (0.3, 0.6, 0.3), 0.8)
        for k in range(5):
            a = 2 * math.pi * k / 5
            m.blob((math.cos(a) * 0.15, 0.12, math.sin(a) * 0.15), (0.14, 0.03, 0.06), stem, rot=rot_matrix((0, 1, 0), -a), rows=6, cols=8)
        m.tube(lambda t: (0.02 * math.sin(t * 3), 0.6 * t, 0), 0.025, stem, rows=4)
        for k in range(6):
            a = 2 * math.pi * k / 6
            m.blob((math.cos(a) * 0.12, 0.62, math.sin(a) * 0.12), (0.09, 0.03, 0.06), P("Petal", (0.75, 0.95, 1.0), 0.2),
                   rot=rot_matrix((0, 1, 0), -a), rows=6, cols=8)
        m.blob((0, 0.64, 0), (0.06,) * 3, P("Heart", (1.0, 0.95, 0.5), 0.2), rows=6, cols=8)

    def shard(M, P):
        m = M["Skin"]
        for k, (x, h, tilt) in enumerate([(0, 0.7, 0), (0.15, 0.45, -0.5), (-0.13, 0.5, 0.5)]):
            m.lathe([(0.0, 0.0), (0.1, 0.12), (0.1, h * 0.7), (0.0, h)], (x, 0, 0), P("Shard", (0.55, 0.8, 1.0), 0.1), cols=6,
                    rot=rot_matrix((0, 0, 1), tilt))

    def echo(M, P):
        m = M["Skin"]
        m.blob((0, 0, 0), (0.28,) * 3, P("Core", (1.0, 0.92, 0.6), 0.1))
        for k, tilt in enumerate((0.0, 1.1, -1.1)):
            m.tube(lambda t: (0.48 * math.cos(t * 2 * math.pi), 0.0, 0.48 * math.sin(t * 2 * math.pi)), 0.03,
                   P("Ring", (1.0, 0.75, 0.35), 0.2), rows=24, cols=6)
            if tilt:
                n = len(m.pos)
                R = rot_matrix((1, 0, 0), tilt)
                for i in range(n - 25 * 7, n):
                    m.pos[i] = D.apply(R, m.pos[i])
                    m.nrm[i] = D.apply(R, m.nrm[i])

    def boulder(M, P):
        lumpy(M["Skin"], (0, 0, 0), (0.7, 0.65, 0.7), P("Rock", (0.5, 0.42, 0.38), 0.9), 50, 0.2)

    def arrow(M, P):  # points along +X (the scripts' firing axis)
        m = M["Skin"]
        R = rot_matrix((0, 1, 0), math.pi / 2)
        m.tube(lambda t: (-0.45 + 0.8 * t, 0.0, 0.0), 0.025, P("Shaft", WOOD), rows=4, cols=8)
        m.lathe([(0.07, 0.0), (0.0, 0.18)], (0.35, 0, 0), P("Tip", STEEL, 0.3), cols=10, rot=rot_matrix((0, 0, 1), -math.pi / 2))
        for sy in (-1, 1):
            m.blob((-0.4, sy * 0.05, 0), (0.08, 0.06, 0.012), P("Feather", (0.9, 0.3, 0.25), 0.8), rows=6, cols=8)
        _ = R

    def bolt(M, P):
        m = M["Skin"]
        m.blob((0, 0, 0), (0.22,) * 3, P("Core", (0.85, 0.95, 1.0), 0.05))
        m.blob((-0.25, 0, 0), (0.3, 0.13, 0.13), P("Trail", (0.35, 0.65, 1.0), 0.05))

    def orb(M, P):
        m = M["Skin"]
        m.blob((0, 0, 0), (0.22,) * 3, P("Core", (1.0, 0.85, 1.0), 0.05))
        m.blob((0, 0, 0), (0.32,) * 3, P("Glow", (0.7, 0.3, 1.0), 0.05), rows=8, cols=12)

    def slime(M, P):
        m = M["Skin"]
        m.lathe([(0.0, 0.0), (0.5, 0.02), (0.55, 0.15), (0.45, 0.45), (0.25, 0.65), (0.0, 0.7)], (0, 0, 0), P("Jelly", (0.45, 0.85, 0.4), 0.15), cols=20)
        for sx in (-1, 1):
            m.blob((sx * 0.16, 0.42, 0.38), (0.08, 0.11, 0.05), P("Eye", WHITE, 0.3), rows=6, cols=8)
            m.blob((sx * 0.16, 0.41, 0.42), (0.045, 0.06, 0.03), P("Pupil", DARK, 0.3), rows=6, cols=8)
        m.blob((0.18, 0.55, 0.22), (0.1, 0.06, 0.06), P("Shine", (0.85, 1.0, 0.85), 0.1), rows=6, cols=8)

    for name, fn, parts in [("tree", tree, None), ("pine", pine, None), ("bush", bush, None), ("rock", rock, None), ("crystal", crystal, None),
                            ("roof", roof, None), ("well", well, None), ("shrine", shrine, None), ("campfire", campfire, None),
                            ("pot", pot, None), ("chest", chest, ["Base", "Lid"]), ("sign", sign, None), ("spikes", spikes, None),
                            ("plate", plate, None), ("coin", coin, None), ("potion", potion, None), ("herb", herb, None), ("shard", shard, None),
                            ("echo", echo, None), ("boulder", boulder, None), ("arrow", arrow, None), ("bolt", bolt, None), ("orb", orb, None),
                            ("slime", slime, None)]:
        write_rigid(name, fn, parts)


if __name__ == "__main__":
    random.seed(7)
    props()
    duel_clips = D.clips()
    for kind, walk in [("hero", 4.0), ("elder", 2.0), ("smith", 2.0), ("merchant", 2.0), ("skeleton", 2.5), ("mage", 2.0), ("golem", 2.0),
                       ("guardian", 3.0)]:
        mesh, mats = humanoid(kind)
        write_skinned(kind, mesh, mats, JOINTS, duel_clips, walk)
    wolf()
    bat()
