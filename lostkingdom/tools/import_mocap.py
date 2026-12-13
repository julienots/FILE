#!/usr/bin/env python3
"""LOST KINGDOM — bakes real motion capture into the game (assets/anim/mocap.lka).

Source: the Carnegie Mellon University Graphics Lab Motion Capture Database (http://mocap.cs.cmu.edu), "free for all
uses", in the BVH conversion by Bruce Hahne (cgspeed), as mirrored at https://github.com/una-dinosauria/cmu-mocap.

Every clip below is retargeted onto the game's 21-bone humanoid skeleton (tools/mocap_lib.py), resampled to 30 fps and
written to a compact binary file the engine loads at start-up (engine/anim/Mocap.cpp):
  * gait cycles (idle, walk, run, sprint): one clean cycle starting at the left heel strike, made seamless, played in
    place and phase-locked to the game's locomotion (game/Animations.cpp);
  * actions: they replace the hand-keyed clip of the same name. The capture is time-warped so its key moment (the
    punch, the impact on the ground...) lands on the original clip's hit window, so gameplay timing is unchanged.
    "body" clips only drive the pelvis, spine and legs (weapon attacks: the arms keep the hand-tuned weapon poses).

Usage: python3 -I tools/import_mocap.py /path/to/cmu-mocap [--preview DIR]
Needs numpy, scipy (and pillow for --preview).

File format (little endian):
  "LKA1" u32 clipCount, then per clip:
  u8 nameLen, name bytes, u8 flags (1 loop, 2 body only, 4 own duration, 8 keeps its travel), f32 fps, u16 frames, f32 anchor (normalised
  time of the key moment, -1 none), f32 stride (metres per gait cycle, 0 otherwise), f32 swing (chest yaw change to the
  anchor, radians), then frames x [3 x i16 pelvis offset (mm), 21 x 4 x i16 quaternion xyzw (/32767)].
"""
import argparse, os, struct, sys
import numpy as np
from scipy.spatial.transform import Rotation as R

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from mocap_lib import BVH, retarget, resample, mirror_pose, game_world, GB, NB, NAMES

FPS = 30
LOOP, BODY, OWN, TRAVEL = 1, 2, 4, 8

# (game clip name, CMU file, mode, selection)
#   mode: "cycle" gait cycle | "loop" seamless loop of a range | "action"
#   selection: (t0, t1) seconds, or ("peak", joint, approx time, pre, post) to centre on the fastest moment near a time,
#              or ("low", t0, t1) to anchor on the lowest pelvis point within a range
CLIPS = [
    # ---- locomotion (phase 0 = left heel strike)
    ("loco_idle", "111_28", "loop", (11.5, 15.5), 0),   # standing still: breathing, small weight shifts
    ("loco_walk_slow", "35_01", "cycle", (0.05, 2.95), 0),   # 1.25 m/s, villagers strolling
    ("loco_walk", "07_12", "cycle", (0.05, 2.15), 0),        # brisk walk, 2 m/s
    ("loco_run", "09_01", "cycle", (0.02, 1.22), 0),         # run, 3.6 m/s
    ("loco_sprint", "09_11", "cycle", (0.02, 1.36), 0),
    # ---- fists and kicks (Astra, brawlers)
    ("jab", "13_17", "action", ("peak", "handR", 1.9, 0.30, 0.35), 0),
    ("hook", "13_17", "action", ("peak", "handL", 20.4, 0.32, 0.38), 0),
    ("uppercut", "13_17", "action", ("peak", "handR", 10.9, 0.40, 0.45), 0),
    ("roundhouse", "135_04", "action", ("peak", "footR", 3.0, 0.60, 0.55), 0),
    # ---- weapon attacks: pelvis, spine and legs only (weight shift, lunge, hip drive)
    ("1h_slash_rl", "02_07", "action", ("peak", "handL", 1.0, 0.35, 0.35), BODY),
    ("1h_slash_lr", "02_07", "action", ("peak", "handL", 3.0, 0.35, 0.35), BODY),
    ("1h_overhead", "02_07", "action", ("peak", "handL", 7.0, 0.45, 0.40), BODY),
    ("1h_thrust", "02_07", "action", ("peak", "handL", 15.2, 0.45, 0.45), BODY),
    ("2h_cleave", "02_07", "action", ("peak", "handL", 10.5, 0.45, 0.45), BODY),
    ("2h_rising", "02_07", "action", ("peak", "handL", 12.0, 0.40, 0.40), BODY),
    ("2h_slam", "02_07", "action", ("peak", "handL", 13.0, 0.55, 0.50), BODY),
    ("spear_thrust", "02_07", "action", ("peak", "handL", 16.5, 0.35, 0.40), BODY),
    # ---- reactions, falls, evasions
    ("hit_light", "91_59", "action", ("peak", "handL", 0.7, 0.25, 0.35), 0),
    ("hit_heavy", "91_59", "action", (0.25, 1.9), 0),
    ("death", "90_18", "action", ("low", 0.1, 1.9), TRAVEL | OWN),
    ("roll", "127_23", "action", ("low", 0.55, 1.6), 0),
    ("land", "13_11", "action", ("low", 2.25, 3.2), 0),
    # ---- work and life
    ("gather_swing", "79_01", "action", ("peak", "handR", 1.0, 0.75, 0.55), 0),
    ("sweep_work", "79_55", "loop", (1.45, 2.85), LOOP),
    ("wave", "111_37", "action", (0.1, 2.6), OWN),
    ("bow_h", "111_02", "action", (0.1, 3.4), OWN),
    ("idle_stretch", "111_32", "action", (0.2, 6.2), OWN),
    ("idle_look", "77_01", "action", (1.0, 6.0), OWN),
    ("talk", "18_08", "loop", (2.0, 6.0), LOOP),
    ("talk_firm", "18_10", "action", (2.0, 4.5), OWN),
]


def load(root, f):
    s = f.split("_")[0]
    return BVH(os.path.join(root, "data", f"{int(s):03d}", f + ".bvh"))


def joint_track(clip, joint):
    pos, _ = game_world(clip["q"], clip["root"])
    return pos[:, GB[joint]] - pos[:, 0]


def make_loop(c, blend=0.25):
    """Makes a clip seamless: the difference between the last and first frame is spread over the whole clip
    (rotations) and the pelvis offset is cross-faded over the last `blend` fraction."""
    q = c["q"].copy(); F = q.shape[0]
    u = np.linspace(0, 1, F)
    for b in range(NB):
        d = R.from_quat(q[0, b]) * R.from_quat(q[-1, b]).inv()
        rv = d.as_rotvec()
        q[:, b] = (R.from_rotvec(rv[None, :] * u[:, None]) * R.from_quat(q[:, b])).as_quat()
    root = c["root"].copy()
    root -= (root[-1] - root[0])[None, :] * u[:, None]
    c = dict(c); c["q"] = q[:-1]; c["root"] = root[:-1]   # last frame == first frame: drop it
    return c


def gait_cycle(full, t0, t1):
    """Finds the left heel strikes (left ankle at its forwardmost point relative to the pelvis) in [t0, t1] and returns
    one cycle, its stride length (m) and the in-place clip (forward travel removed, sway and bounce kept)."""
    c = resample(full, 120)
    z = joint_track(c, "footL")[:, 2]
    a, b = int(t0 * 120), int(t1 * 120)
    zz = np.convolve(z, np.ones(9) / 9, "same")
    peaks = [i for i in range(max(a, 5), min(b, len(zz) - 5)) if zz[i] == zz[i - 5:i + 6].max()]
    if len(peaks) < 2:   # short captures: cut between two rearmost points instead, the loop is re-phased below
        peaks = [i for i in range(max(a, 5), min(b, len(zz) - 5)) if zz[i] == zz[i - 5:i + 6].min()]
    if len(peaks) < 2:
        raise SystemExit(f"no gait cycle found in {t0}-{t1}s")
    # the cycle whose length is closest to the median
    lens = np.diff(peaks)
    k = int(np.argmin(np.abs(lens - np.median(lens))))
    s, e = peaks[k], peaks[k + 1]
    stride = float(c["travel"][e, 2] - c["travel"][s, 2])
    sub = {k_: (v[s:e + 1] if isinstance(v, np.ndarray) else v) for k_, v in c.items()}
    n = int(round((e - s) / 120 * FPS))
    sub = resample(sub, n / ((e - s) / 120))     # exactly n frames per cycle (+1, dropped by make_loop)
    tr = sub["travel"] - sub["travel"][:1]
    lin = np.linspace(0, 1, len(tr))[:, None] * (tr[-1:] - tr[:1])
    sub["root"] = sub["root"] + (tr - lin) * [1, 0, 1]   # lateral sway and forward surge, no net travel
    lp = make_loop(sub)
    k0 = int(np.argmax(joint_track(lp, "footL")[:, 2]))   # phase 0 = left foot forwardmost (heel strike)
    lp["q"] = np.roll(lp["q"], -k0, axis=0); lp["root"] = np.roll(lp["root"], -k0, axis=0)
    return lp, stride


def chest_yaw(q, f):
    w = R.from_quat(q[f, GB["root"]]) * R.from_quat(q[f, GB["spine"]]) * R.from_quat(q[f, GB["chest"]])
    v = w.apply([0, 0, 1])
    return np.arctan2(v[0], v[2])


def bake(root, name, f, mode, sel, flags):
    bvh = load(root, f)
    full = retarget(bvh, heading="track" if mode == "cycle" else "start")
    full["travel"][:, 1] = 0
    stride, anchor = 0.0, -1.0
    if mode == "cycle":
        c, stride = gait_cycle(full, *sel)
        flags |= LOOP
    else:
        c30 = resample(full, FPS)
        if sel[0] == "peak":
            _, joint, tt, pre, post = sel
            sp = np.linalg.norm(np.diff(joint_track(c30, joint), axis=0), axis=1)
            lo, hi = int((tt - 0.4) * FPS), int((tt + 0.4) * FPS)
            pk = lo + int(np.argmax(sp[lo:hi]))
            t0, t1, ta = pk / FPS - pre, pk / FPS + post, pk / FPS
        elif sel[0] == "low":
            _, t0, t1 = sel
            y = c30["root"][int(t0 * FPS):int(t1 * FPS), 1]
            ta = t0 + int(np.argmin(y)) / FPS
        else:
            t0, t1 = sel; ta = None
        c = resample(full, FPS, t0, t1)
        # the clip starts where the character stands: travel relative to the first frame, facing +Z
        # only a fall keeps its travel: everywhere else the game moves the character itself (lunges, dodges,
        # knock-backs), so the pelvis stays over the spot and only bobs
        if flags & TRAVEL:
            c["root"] = c["root"] + (c["travel"] - c["travel"][:1]) * [1, 0, 1]
        if mode == "loop":
            c = make_loop(c); flags |= LOOP
        if ta is not None:
            anchor = (ta - t0) / (t1 - t0)
    q = c["q"]
    for b in range(NB):   # hemisphere continuity after all the processing
        for k in range(1, q.shape[0]):
            if np.dot(q[k, b], q[k - 1, b]) < 0: q[k, b] *= -1
    swing = 0.0
    if anchor >= 0:
        swing = float(np.angle(np.exp(1j * (chest_yaw(q, int(anchor * (len(q) - 1))) - chest_yaw(q, 0)))))
    return dict(name=name, flags=flags, fps=float(FPS), q=q, root=c["root"], anchor=anchor, stride=stride, swing=swing)


def write(clips, path):
    with open(path, "wb") as o:
        o.write(b"LKA1"); o.write(struct.pack("<I", len(clips)))
        for c in clips:
            nm = c["name"].encode()
            F = c["q"].shape[0]
            o.write(struct.pack("<B", len(nm))); o.write(nm)
            o.write(struct.pack("<BfHfff", c["flags"], c["fps"], F, c["anchor"], c["stride"], c["swing"]))
            for k in range(F):
                r = np.clip(np.round(c["root"][k] * 1000), -32767, 32767).astype("<i2")
                qq = np.clip(np.round(c["q"][k] * 32767), -32767, 32767).astype("<i2")
                o.write(r.tobytes()); o.write(qq.tobytes())


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("cmu")
    ap.add_argument("--out", default=os.path.join(os.path.dirname(__file__), "..", "assets", "anim", "mocap.lka"))
    ap.add_argument("--preview")
    a = ap.parse_args()
    out = []
    for name, f, mode, sel, flags in CLIPS:
        c = bake(a.cmu, name, f, mode, sel, flags)
        F = c["q"].shape[0]
        print(f"{name:14s} {f:7s} {F:4d} frames {F / FPS:5.2f}s anchor {c['anchor']:5.2f} stride {c['stride']:4.2f} swing {np.degrees(c['swing']):6.1f}")
        out.append(c)
        if a.preview:
            from mocap_preview import sheet
            os.makedirs(a.preview, exist_ok=True)
            sheet(c, os.path.join(a.preview, name + ".png"), n=min(12, F), size=120, title=f"{name} ({f})")
    os.makedirs(os.path.dirname(os.path.abspath(a.out)), exist_ok=True)
    write(out, a.out)
    print(f"{a.out}: {os.path.getsize(a.out) / 1024:.0f} KiB, {len(out)} clips")


if __name__ == "__main__":
    main()
