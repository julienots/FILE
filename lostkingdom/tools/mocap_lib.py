"""LOST KINGDOM — motion capture helpers (BVH reader, forward kinematics, retargeting onto the game skeleton).

The game's humanoid skeleton (game/Characters.cpp) has 21 bones whose rest pose is "arms hanging, legs straight,
facing +Z, left side on +X", with identity local rotations. A clip stores one local rotation per bone and a pelvis
offset per frame.

Retargeting is done on world orientations, so the two skeletons can have different proportions and joint counts:
  W_game(bone, f) = R_mocap(joint, f) * R_mocap(joint, 0)^-1 * A(bone)
where frame 0 of every CMU BVH file is a T-pose facing +Z (cgspeed release) and A(bone) is the rotation that takes
the game bone's rest direction onto the same segment in that T-pose. Local rotations follow from the parents'
world orientations. Only rotations transfer; the pelvis translation is scaled by the leg-length ratio.
"""
import re
import numpy as np
from scipy.spatial.transform import Rotation as R

# ---- game skeleton (must match game/Characters.cpp) --------------------------------------------------------------
NAMES = ["root", "spine", "chest", "neck", "head", "shL", "uarmL", "larmL", "handL", "shR", "uarmR", "larmR", "handR",
         "thighL", "shinL", "footL", "thighR", "shinR", "footR", "propR", "propL"]
PARENT = [-1, 0, 1, 2, 3, 2, 5, 6, 7, 2, 9, 10, 11, 0, 13, 14, 0, 16, 17, 12, 8]
OFFSET = np.array([
    [0, 0.98, 0], [0, 0.12, 0], [0, 0.2, 0], [0, 0.2, 0], [0, 0.1, 0],
    [0.07, 0.15, 0], [0.12, 0, 0], [0.02, -0.28, 0], [0.01, -0.25, 0],
    [-0.07, 0.15, 0], [-0.12, 0, 0], [-0.02, -0.28, 0], [-0.01, -0.25, 0],
    [0.1, -0.03, 0], [0, -0.43, 0], [0, -0.42, 0],
    [-0.1, -0.03, 0], [0, -0.43, 0], [0, -0.42, 0],
    [0, -0.07, 0.02], [0, -0.07, 0.02]], dtype=np.float64)
NB = len(NAMES)
GB = {n: i for i, n in enumerate(NAMES)}
GAME_LEG = 0.43 + 0.42
GAME_ANKLE = 0.98 - 0.03 - GAME_LEG   # ankle height above the ground in the rest pose

# game bone -> (mocap joint giving the orientation, mocap joint/end giving the segment direction, game rest direction,
#               alignment mode: "dir" full direction, "yaw" horizontal only (feet keep their own pitch))
MAP = {
    "root":   ("Hips", "Spine1", (0, 1, 0), "dir"),
    "spine":  ("Spine", "Spine1", (0, 1, 0), "dir"),
    "chest":  ("Spine1", "Neck1", (0, 1, 0), "dir"),
    "neck":   ("Neck1", "Head", (0, 1, 0), "dir"),
    "head":   ("Head", "Head_end", (0, 1, 0), "dir"),
    "shL":    ("LeftShoulder", "LeftArm", (1, 0, 0), "dir"),
    "uarmL":  ("LeftArm", "LeftForeArm", (0.02, -0.28, 0), "dir"),
    "larmL":  ("LeftForeArm", "LeftHand", (0.01, -0.25, 0), "dir"),
    "handL":  ("LeftHand", "LeftHandIndex1", (0, -1, 0.1), "dir"),
    "shR":    ("RightShoulder", "RightArm", (-1, 0, 0), "dir"),
    "uarmR":  ("RightArm", "RightForeArm", (-0.02, -0.28, 0), "dir"),
    "larmR":  ("RightForeArm", "RightHand", (-0.01, -0.25, 0), "dir"),
    "handR":  ("RightHand", "RightHandIndex1", (0, -1, 0.1), "dir"),
    "thighL": ("LeftUpLeg", "LeftLeg", (0, -1, 0), "dir"),
    "shinL":  ("LeftLeg", "LeftFoot", (0, -1, 0), "dir"),
    "footL":  ("LeftFoot", "LeftToeBase", (0, 0, 1), "yaw"),
    "thighR": ("RightUpLeg", "RightLeg", (0, -1, 0), "dir"),
    "shinR":  ("RightLeg", "RightFoot", (0, -1, 0), "dir"),
    "footR":  ("RightFoot", "RightToeBase", (0, 0, 1), "yaw"),
}


# ---- BVH --------------------------------------------------------------------------------------------------------
class BVH:
    def __init__(self, path):
        txt = open(path).read()
        head, motion = txt.split("MOTION")
        self.names, self.parent, self.offset, self.channels = [], [], [], []
        stack, last = [], -1
        tok = head.split()
        i = 0
        while i < len(tok):
            t = tok[i]
            if t in ("ROOT", "JOINT"):
                self.names.append(tok[i + 1]); self.parent.append(stack[-1] if stack else -1)
                self.offset.append(None); self.channels.append([]); last = len(self.names) - 1; i += 2; continue
            if t == "End":
                p = stack[-1]
                self.names.append(self.names[p] + "_end"); self.parent.append(p); self.offset.append(None)
                self.channels.append([]); last = len(self.names) - 1; i += 2; continue
            if t == "{": stack.append(last)
            elif t == "}": stack.pop()
            elif t == "OFFSET":
                self.offset[stack[-1]] = [float(tok[i + 1]), float(tok[i + 2]), float(tok[i + 3])]; i += 4; continue
            elif t == "CHANNELS":
                n = int(tok[i + 1]); self.channels[stack[-1]] = tok[i + 2:i + 2 + n]; i += 2 + n; continue
            i += 1
        self.offset = np.array(self.offset)
        lines = motion.strip().splitlines()
        self.nframes = int(lines[0].split(":")[1])
        self.dt = float(lines[1].split(":")[1])
        self.data = np.array([[float(v) for v in l.split()] for l in lines[2:2 + self.nframes]])
        self.index = {n: i for i, n in enumerate(self.names)}

    def fk(self):
        """Global rotations (scipy Rotation array per joint, length F) and positions (F, J, 3)."""
        F, J = self.nframes, len(self.names)
        pos = np.zeros((F, J, 3)); rots = [None] * J
        col = 0
        local_rot, local_pos = [None] * J, [None] * J
        for j in range(J):
            ch = self.channels[j]
            lp = np.tile(self.offset[j], (F, 1))
            rot = R.identity(F)
            if ch:
                vals = self.data[:, col:col + len(ch)]; col += len(ch)
                order, angles = "", []
                for k, c in enumerate(ch):
                    if c.endswith("position"):
                        lp[:, "XYZ".index(c[0])] = vals[:, k]
                    else:
                        order += c[0]; angles.append(vals[:, k])
                if order:
                    rot = R.from_euler(order, np.stack(angles, 1), degrees=True)   # intrinsic (upper-case) Z*Y*X
            local_rot[j], local_pos[j] = rot, lp
        for j in range(J):
            p = self.parent[j]
            if p < 0:
                rots[j] = local_rot[j]; pos[:, j] = local_pos[j]
            else:
                rots[j] = rots[p] * local_rot[j]
                pos[:, j] = pos[:, p] + rots[p].apply(local_pos[j])
        return rots, pos


def _from_to(a, b):
    a = np.asarray(a, float); b = np.asarray(b, float)
    a = a / np.linalg.norm(a); b = b / np.linalg.norm(b)
    v = np.cross(a, b); c = float(np.dot(a, b))
    if np.linalg.norm(v) < 1e-8:
        if c > 0: return R.identity()
        axis = np.cross(a, [1, 0, 0]) if abs(a[0]) < 0.9 else np.cross(a, [0, 1, 0])
        return R.from_rotvec(axis / np.linalg.norm(axis) * np.pi)
    ang = np.arctan2(np.linalg.norm(v), c)
    return R.from_rotvec(v / np.linalg.norm(v) * ang)


def game_world(local_q, root_off):
    """Forward kinematics of the game skeleton. local_q: (F, NB, 4) xyzw; root_off (F, 3). Returns positions (F,NB,3)."""
    F = local_q.shape[0]
    pos = np.zeros((F, NB, 3)); wr = [None] * NB
    for b in range(NB):
        lr = R.from_quat(local_q[:, b])
        off = np.tile(OFFSET[b], (F, 1)) + (root_off if b == 0 else 0)
        p = PARENT[b]
        if p < 0:
            wr[b] = lr; pos[:, b] = off
        else:
            wr[b] = wr[p] * lr; pos[:, b] = pos[:, p] + wr[p].apply(off)
    return pos, wr


def retarget(bvh, frames=None, heading="start", mirror=False):
    """Retargets a BVH onto the game skeleton.
    frames: slice of motion frames (frame 0 is the T-pose and always used as reference).
    heading: "start" faces +Z at the first frame of the range, "track" removes the low-passed heading at every
             frame (gait cycles), "none" keeps the capture's orientation.
    Returns dict(q=(F,NB,4), root=(F,3) pelvis offset in metres, travel=(F,3) world path of the pelvis (metres, in the
    clip's frame), pos=game joint positions, fps)."""
    rots, pos = bvh.fk()
    ix = bvh.index
    # scale: capture leg length vs game leg
    legm = np.linalg.norm(pos[0, ix["LeftLeg"]] - pos[0, ix["LeftUpLeg"]]) + np.linalg.norm(pos[0, ix["LeftFoot"]] - pos[0, ix["LeftLeg"]])
    scale = GAME_LEG / legm
    A, ref = {}, {}
    for g, (j, c, d, mode) in MAP.items():
        seg = pos[0, ix[c]] - pos[0, ix[j]]
        dd = np.array(d, float)
        if mode == "yaw":
            seg = seg * [1, 0, 1]; dd = dd * [1, 0, 1]
        A[g] = _from_to(dd, seg)
        ref[g] = rots[ix[j]][0]
    if frames is None:
        frames = slice(1, bvh.nframes)
    idx = np.arange(bvh.nframes)[frames]
    F = len(idx)
    W = {}
    for g, (j, c, d, mode) in MAP.items():
        W[g] = rots[ix[j]][idx] * ref[g].inv() * A[g]
    hips = pos[idx, ix["Hips"]] * scale
    hips0 = pos[0, ix["Hips"]] * scale
    # heading of the pelvis (yaw of its forward axis)
    fwd = W["root"].apply([0, 0, 1])
    yaw = np.unwrap(np.arctan2(fwd[:, 0], fwd[:, 2]))
    if heading == "start":
        h = np.full(F, np.mean(yaw[:min(6, F)]))
    elif heading == "track":
        k = max(1, int(round(0.6 / (bvh.dt))))   # ~0.6 s low-pass (about one walk cycle)
        pad = np.concatenate([np.full(k, yaw[0]), yaw, np.full(k, yaw[-1])])
        h = np.convolve(pad, np.ones(2 * k + 1) / (2 * k + 1), mode="same")[k:-k]
    else:
        h = np.zeros(F)
    Hinv = R.from_rotvec(np.stack([np.zeros(F), -h, np.zeros(F)], 1))
    for g in W:
        W[g] = Hinv * W[g]
    travel = Hinv.apply(hips - hips[0]) if heading != "track" else None
    if heading == "track":
        # path: integrate the de-rotated velocity, so a curved capture becomes a straight walk along +Z
        vel = np.diff(hips, axis=0, prepend=hips[:1])
        travel = np.cumsum(Hinv.apply(vel), axis=0)
    # pelvis height from the floor, not from the T-pose frame (which some files place above or below the floor):
    # the floor is where the ankles are at their lowest over the whole capture; the game's ankle sits 10 cm above it
    ank = np.minimum(pos[1:, ix["LeftFoot"], 1], pos[1:, ix["RightFoot"], 1]) * scale
    floor = np.percentile(ank, 2)
    root = np.zeros((F, 3))
    root[:, 1] = (hips[:, 1] - floor) + GAME_ANKLE - OFFSET[0, 1]
    # local rotations
    q = np.zeros((F, NB, 4)); q[..., 3] = 1
    world = [None] * NB
    for b, n in enumerate(NAMES):
        if n in W:
            world[b] = W[n]
        else:
            world[b] = world[PARENT[b]]   # props follow their hand
    for b in range(NB):
        p = PARENT[b]
        lr = world[b] if p < 0 else world[p].inv() * world[b]
        q[:, b] = lr.as_quat()
    if mirror:
        q, travel = mirror_pose(q), travel * [-1, 1, 1]
    # continuity: keep consecutive quaternions in the same hemisphere
    for b in range(NB):
        for f in range(1, F):
            if np.dot(q[f, b], q[f - 1, b]) < 0: q[f, b] *= -1
    return dict(q=q, root=root, travel=travel, fps=1.0 / bvh.dt)


SWAP = [GB[n.replace("L", "#").replace("R", "L").replace("#", "R")] if n[-1] in "LR" else i for i, n in enumerate(NAMES)]


def mirror_pose(q):
    """Left/right mirror (X axis): swap sides, quaternion (x,y,z,w) -> (x,-y,-z,w)."""
    m = q[:, SWAP].copy()
    m[..., 1] *= -1; m[..., 2] *= -1
    return m


def resample(clip, fps_out, t0=0.0, t1=None):
    """Resamples a retargeted clip (slerp on rotations, linear on translation) at fps_out between t0 and t1 (s)."""
    fps = clip["fps"]; F = clip["q"].shape[0]
    dur = (F - 1) / fps
    if t1 is None: t1 = dur
    n = max(2, int(round((t1 - t0) * fps_out)) + 1)
    ts = np.linspace(t0, t1, n) * fps
    i0 = np.clip(np.floor(ts).astype(int), 0, F - 1); i1 = np.clip(i0 + 1, 0, F - 1); f = (ts - i0)[:, None]
    q = np.zeros((n, NB, 4))
    for b in range(NB):
        a, c = clip["q"][i0, b], clip["q"][i1, b]
        d = np.sum(a * c, 1, keepdims=True); c = np.where(d < 0, -c, c); d = np.abs(d)
        # nlerp is accurate at 120 fps source spacing
        v = a * (1 - f) + c * f
        q[:, b] = v / np.linalg.norm(v, axis=1, keepdims=True)
    out = dict(q=q, root=clip["root"][i0] * (1 - f) + clip["root"][i1] * f,
               travel=clip["travel"][i0] * (1 - f) + clip["travel"][i1] * f, fps=fps_out)
    return out
