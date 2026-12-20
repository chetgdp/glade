# Writes src/soma77_data.h: the SOMA xlo body mesh bound to the 77 joints of Kimodo's SOMASkeleton77,
# the inverse bind matrices, the joint tree and the Kimodo clips listed in CLIPS.
#
#   uv run --no-project --python 3.12 --with numpy --with usd-core --with torch \
#       python bake_soma77.py [soma_dir] [kimodo_repo] [clips_dir]
#
# Sources:
#   soma_dir/SOMA_template_rig.usda   c_skin_xlo: 612 vertices in the bind (A) pose, cm, weights on
#                                     110 joints = Root + the 77 + 32 twist joints.
#   kimodo_repo/kimodo/skeleton/definitions.py           the 77 joint names, order and parents.
#   kimodo_repo/kimodo/assets/skeletons/somaskel77/      joints.p (T-pose joint positions, m, Hips at 0),
#                                                        skin_standard.npz (bind_rig_transform).
#   clips_dir/*.npz                   Kimodo outputs: local_rot_mats [F,77,3,3], root_positions [F,3],
#                                     posed_joints [F,77,3].
#
# Kimodo rotations are relative to its standard T-pose: every joint frame is the world frame there.
# bind_rig_transform is each joint's bind (A-pose) transform in that convention, so
#   skin(j) = [G(j) | P(j)] * inverse(bind_rig_transform(j))
# poses bind-pose vertices exactly as Kimodo's own viewer does (kimodo/viz/soma_skin.py), and
# identity local rotations give the T-pose. Units in the header are metres, +Y up, +Z forward.
import re, sys
import numpy as np
import torch
from pxr import Usd, UsdGeom, UsdSkel

soma = sys.argv[1] if len(sys.argv) > 1 else "/Users/che/sequences/soma"
km = sys.argv[2] if len(sys.argv) > 2 else "/tmp/km"
clips = sys.argv[3] if len(sys.argv) > 3 else f"{soma}/kimodo"
sk77 = f"{km}/kimodo/assets/skeletons/somaskel77"

# The 77 joints, in Kimodo's order.
src = open(f"{km}/kimodo/skeleton/definitions.py").read()
blk = src[src.index("class SOMASkeleton77"):src.index("class SOMASkeleton30")]
blk = blk[blk.index("bone_order_names_with_parents"):]
pairs = re.findall(r'\("(\w+)",\s*(None|"\w+")\)', blk)
names = [a for a, _ in pairs]
parent = np.array([-1 if b == "None" else names.index(b.strip('"')) for _, b in pairs])
NJ = len(names)
assert NJ == 77 and all(parent[i] < i for i in range(NJ))
skin = np.load(f"{sk77}/skin_standard.npz")
assert [str(x) for x in skin["rig_joint_names"]] == names
bind = skin["bind_rig_transform"].astype(np.float64)          # [77,4,4], column vectors, metres
inv_bind = np.linalg.inv(bind)
tpose = torch.load(f"{sk77}/joints.p").squeeze().numpy().astype(np.float64)   # [77,3]

# The xlo mesh and its weights on the template rig's 110 joints.
stage = Usd.Stage.Open(f"{soma}/SOMA_template_rig.usda")
skel = UsdSkel.Skeleton(stage.GetPrimAtPath("/OUTPUT/c_skeleton_grp/Root"))
ujoints = [str(j) for j in skel.GetJointsAttr().Get()]
ubind = np.array([np.array(m) for m in skel.GetBindTransformsAttr().Get()])[:, 3, :3] / 100.0
prim = stage.GetPrimAtPath("/OUTPUT/c_geometry_grp/MainMesh/Meshes/c_skin_xlo")
mesh = UsdGeom.Mesh(prim)
binding = UsdSkel.BindingAPI(prim)
V = np.array(mesh.GetPointsAttr().Get(), np.float64) / 100.0
mj = binding.GetJointsAttr().Get()
mmap = np.array([ujoints.index(str(j)) for j in mj] if mj else range(len(ujoints)))
ji = np.array(binding.GetJointIndicesAttr().Get())
jw = np.array(binding.GetJointWeightsAttr().Get(), np.float64)
per = ji.size // len(V)
ji = mmap[ji.reshape(len(V), per)]
jw = jw.reshape(len(V), per)

# Source joint -> one of the 77: the joint of the same name, else its nearest ancestor that has one.
# That folds only the twist joints (into the limb bone they ride on) and Root (into Hips).
def to77(path):
    parts = path.split("/")
    while parts and parts[-1] not in names: parts.pop()
    return names.index(parts[-1]) if parts else 0
fold = np.array([to77(j) for j in ujoints])
folded = sorted({ujoints[i].rsplit("/", 1)[-1] for i in range(len(ujoints)) if ujoints[i].rsplit("/", 1)[-1] not in names})
assert sorted(set(fold)) == list(range(NJ))
# The two rigs must be the same bind pose for bind_rig_transform to apply to this mesh.
bind_err = np.abs(ubind[[next(i for i, j in enumerate(ujoints) if j.rsplit("/", 1)[-1] == n) for n in names]] - bind[:, :3, 3]).max()
assert bind_err < 0.005, bind_err

W = np.zeros((len(V), NJ))
np.add.at(W, (np.repeat(np.arange(len(V)), per), fold[ji].ravel()), jw.ravel())
W /= W.sum(1, keepdims=True)
used = (W > 0).sum(1)
top = np.argsort(-W, 1)[:, :4]
w4 = np.take_along_axis(W, top, 1)
dropped = 1.0 - w4.sum(1)
w4 /= w4.sum(1, keepdims=True)
j4 = np.where(w4 > 0, top, 0).astype(np.uint8)

# Fan-triangulate the polygons.
cnt = np.array(mesh.GetFaceVertexCountsAttr().Get())
idx = np.array(mesh.GetFaceVertexIndicesAttr().Get())
tris, o = [], 0
for c in cnt:
    for k in range(1, c - 1): tris.append((idx[o], idx[o + k], idx[o + k + 1]))
    o += c
ib = np.array(tris, np.uint16)
assert len(V) < 65536

# The clips: frames [first, last] of a Kimodo output each, stored one after another.
#   DANCE  the first test clip, whole.
#   STAND  one frame, held while the player is on the ground.
#   JUMP   from the frame the feet leave the ground to standing again. The game carries the body
#          through the air, so the flight frames lose the jump's own rise (see below) and the game
#          picks the flight frame from the vertical speed. From SOMA77_JUMP_LAND, the touchdown,
#          the clip plays in time.
# Kimodo prompt for jump_02 (sample 2 of 4, seed 1, 3 s, no post-processing): "A person stands still,
# then jumps straight up high with both feet, lands on both feet in the same spot, and stands still."
JUMP_SRC, JUMP_LIFT, JUMP_LAND, JUMP_END = f"{clips}/jump/jump_02.npz", 42, 58, 70   # [chosen] from foot_contacts and root height
#   WALK   one cycle of a run, a loop, in place: clips/anim/walk.npz, cut by clips/anim/clip_tool.py
#          (`loop`: frames 84-104 of the take, tail faded into the start, turned onto +Z, the travel
#          taken out of the root and kept in the file as `stride`, m per cycle). The game advances
#          the cycle by distance covered / SOMA77_WALK_STRIDE.
# Kimodo prompt for the walk (anim/raw/sprint_s2/sprint_s2_00.npz, seed 2, sample 0 of 2, 4 s, no
# post-processing): "A person sprints forward at full speed."
#   UPHILL one cycle of a climb, a loop, in place: clips/anim/uphill.npz (`clip_tool.py loop --a 73
#          --b 97 --climb`: the take climbs 0.53 m per 0.71 m cycle, 36.4 degrees; its rise is
#          taken out with the travel, and the feet keep that incline through the origin). The frames
#          are then rotated by 15 so that a phase shows the same foot ahead as in WALK. The game
#          advances the cycle by horizontal distance / SOMA77_UPHILL_STRIDE.
# Source take: anim/raw/uprun_s2/uprun_s2_00.npz (Kimodo, seed 2, sample 0 of 2, 4 s; prompt not
# kept with the file).
#   CROUCH one cycle of a crouched walk, a loop, in place: clips/anim/crouch.npz (`clip_tool.py loop
#          --travel 0.5`, which picked frames 65-101; then the frames rotated by -6 so that a phase
#          shows the same foot ahead as in WALK). The game advances the cycle by distance covered /
#          SOMA77_CROUCH_STRIDE.
#   CROUCH_IDLE one frame of the same take, both feet down: clips/anim/crouch_idle.npz
#          (`clip_tool.py cut ... 43 43 --pin`).
# Source take: anim/raw/crouch_s2/crouch_s2_00.npz (Kimodo, seed 2, sample 0 of 2, 5 s; prompt not
# kept with the file).
#   SLIDE  a kneeling hold, a loop without travel, shown while the game slides: clips/anim/slide.npz
#          (`clip_tool.py loop --still --a 94 --b 114 --lean 18 --low 0.04`: the take kneels upright
#          on both knees; the cut leans it back 18 degrees from the knees up and sets the knee
#          joints 4 cm over the ground).
# Source take: anim/raw/kneeslide_s1/kneeslide_s1_00.npz (Kimodo, seed 1, sample 0 of 2, 4 s; prompt
# not kept with the file).
#   GDASH  one lunge step, not a loop, in place, shown over the game's ground dash: clips/anim/gdash.npz
#          (`clip_tool.py cut ... 20 40 --face --pin`: from the lifted knee through the long step to
#          the rear leg coming forward). The game picks the frame by the dash's progress.
# Source take: anim/raw/gdash_s1/gdash_s1_00.npz (Kimodo, seed 1, sample 0 of 2, 3 s; prompt not
# kept with the file).
#   ADASH  a leap with both arms reaching ahead, not a loop, in place, shown over the game's air
#          dash: clips/anim/adash.npz (`clip_tool.py cut ... 40 54 --face --pitch 25 --low 0 --pin`:
#          one long step of the take, tipped forward 25 degrees about the hips, its lowest foot
#          joint at the capsule's bottom). The game picks the frame by the dash's progress.
# Source take: anim/raw/adash_s2/adash_s2_01.npz (Kimodo, seed 2, sample 1 of 2, 3 s; prompt not
# kept with the file).
#   DJUMP  the flight of a running long jump, not a loop, in place, shown in the airtime of the
#          game's dash jump: clips/anim/dashjump.npz (`clip_tool.py cut ... 36 46 --face --flight
#          --pin`: lift-off in a split to both feet reaching ahead, a ballistic arc taken out of the
#          hips). The game picks the frame by vertical speed, as for JUMP's flight.
# Source take: anim/raw/dashjump_s1/dashjump_s1_01.npz (Kimodo, seed 1, sample 1 of 2, 3 s; prompt
# not kept with the file).
#   DDASH  a downward strike in the air, not a loop, in place, shown from the tick of the game's
#          down dash: clips/anim/downdash.npz (`clip_tool.py cut ... 27 33 --yaw -33 --feet0 --pin`:
#          the body stretched at the top of a hop, the right arm swung down from overhead; turned
#          back onto +Z by hand, the lowest foot joint of every frame at the capsule's bottom).
#          The game plays it in time and holds the last frame.
# Source take: anim/raw/downdash_s2/downdash_s2_01.npz (Kimodo, seed 2, sample 1 of 2, 3 s; prompt
# not kept with the file).
#   WHOLD  a cling to a wall ahead (+Z), a loop without travel, shown while the game's wall hold
#          acts: clips/anim/wallhold.npz (`clip_tool.py loop ... --still --a 22 --b 45 --pitch 20
#          --low 0.3 --reach 0.36`: knees drawn up toward the wall, hands at head height; tipped
#          toward the wall by hand, the lowest joint 0.3 m over the capsule's bottom, the foremost
#          joint 0.36 m ahead of the capsule's axis, 4 cm short of the wall it is pressed against).
# Source take: anim/raw/wallhold_s1/wallhold_s1_00.npz (Kimodo, seed 1, sample 0 of 2, 4 s; prompt
# not kept with the file).
#   MANTLE a climb onto a ledge ahead (+Z), not a loop, in place, shown while the game's mantle
#          carries the body: clips/anim/mantle.npz (`clip_tool.py cut ... 16 58 --feet0 --pin
#          --reach 0.36`: the right knee comes up, the hands reach ahead and press down, the left
#          leg follows, the body stands; the lowest foot joint of every frame at the capsule's
#          bottom, a frame moved back where a foot joint is more than 0.36 m ahead of the capsule's
#          axis). The game picks the frame by the mantle's progress.
# Source take: anim/raw/mantle_s1/mantle_s1_00.npz (Kimodo, seed 1, sample 0 of 2, 3 s; prompt
# not kept with the file).
#   LANDING a landing, not a loop, feet planted, shown after a touchdown without ground speed:
#          clips/anim/landing.npz (`clip_tool.py cut ... 45 72 --stand`: touchdown on the toes with
#          the legs straight, a squat down to hips at 0.43 m, standing up; the last frame over the
#          capsule's axis). The game scales the squat's depth and the time by the impact speed.
# Source take: anim/raw/landing_s2/landing_s2_00.npz (Kimodo, seed 2, sample 0 of 2, 3 s; prompt
# not kept with the file).
#   KNIFE  the right arm with a knife, not a loop, three parts one after another, read by the knife
#          layer for the right arm's four joints only (the rest of each frame is the take's own
#          stance and is not shown): clips/anim/knife.npz (`clip_tool.py join`).
#          0..5   a guard, the hand ahead of the right shoulder, into a straight thrust (stab)
#          6..15  SOMA77_KNIFE_SWIPE: the arm out to the right, then across the chest to the left
#          16..26 SOMA77_KNIFE_THROW: the hand cocked beside the head, an overhand throw, the arm out
# Source takes: anim/raw/stab_s1/stab_s1_00.npz frames 12-17, anim/raw/swipe_s1/swipe_s1_00.npz
# frames 30-39, anim/raw/throw_s2/throw_s2_00.npz frames 30-40 (Kimodo, 3 s each; prompts not kept
# with the files).
CLIPS = [("DANCE", f"{clips}/dance1.npz", 0, None), ("STAND", JUMP_SRC, 0, 0), ("JUMP", JUMP_SRC, JUMP_LIFT, JUMP_END),
         ("WALK", f"{clips}/anim/walk.npz", 0, None), ("UPHILL", f"{clips}/anim/uphill.npz", 0, None),
         ("CROUCH", f"{clips}/anim/crouch.npz", 0, None), ("CROUCH_IDLE", f"{clips}/anim/crouch_idle.npz", 0, 0),
         ("SLIDE", f"{clips}/anim/slide.npz", 0, None), ("GDASH", f"{clips}/anim/gdash.npz", 0, None),
         ("ADASH", f"{clips}/anim/adash.npz", 0, None), ("DJUMP", f"{clips}/anim/dashjump.npz", 0, None),
         ("DDASH", f"{clips}/anim/downdash.npz", 0, None), ("AJUMP", f"{clips}/anim/airjump.npz", 0, None),
         ("WJUMP", f"{clips}/anim/walljump.npz", 0, None), ("WHOLD", f"{clips}/anim/wallhold.npz", 0, None),
         ("MANTLE", f"{clips}/anim/mantle.npz", 0, None), ("FALL", f"{clips}/anim/fall.npz", 0, None),
         ("LANDING", f"{clips}/anim/landing.npz", 0, None), ("BHOP", f"{clips}/anim/bhop.npz", 0, None),
         ("KNIFE", f"{clips}/anim/knife.npz", 0, None)]
KNIFE_MARKS = np.load(f"{clips}/anim/knife.npz")["marks"]
assert len(KNIFE_MARKS) == 3 and KNIFE_MARKS[0] == 0

def load(path, a, b):
    d = np.load(path)
    L = d["local_rot_mats"].astype(np.float64)
    assert L.shape[1:] == (NJ, 3, 3)
    # Play in place: a raw take starts over the feet; its travel stays in the root track. A clip
    # from clip_tool.py (anim/) is already in place: its root track is kept as cut, so a frame
    # that `--reach` moved back off the capsule's axis stays back (WJUMP's first frames).
    stride = float(d["stride"]) if "stride" in d else 0.0
    start = np.array([d["root_positions"][0, 0], 0.0, d["root_positions"][0, 2]], np.float64) * ("/anim/" not in path)
    b = len(L) - 1 if b is None else b
    return L[a:b + 1], d["root_positions"][a:b + 1] - start, d["posed_joints"][a:b + 1] - start, stride
parts = [load(p, a, b) for _, p, a, b in CLIPS]
WALK_STRIDE, UPHILL_STRIDE, CROUCH_STRIDE = (parts[[c[0] for c in CLIPS].index(n)][3] for n in ("WALK", "UPHILL", "CROUCH"))
assert WALK_STRIDE > 0.0 and UPHILL_STRIDE > 0.0 and CROUCH_STRIDE > 0.0
clip_frames = np.array([len(p[0]) for p in parts])
clip_first = np.concatenate([[0], np.cumsum(clip_frames)[:-1]])
L, root, ref = (np.concatenate([p[k] for p in parts]) for k in range(3))
NF = len(L)

def quat(R):
    """Rotation matrices [...,3,3] -> unit quaternions [...,4] (x, y, z, w), w >= 0."""
    m = R.reshape(-1, 3, 3)
    K = np.zeros((len(m), 4, 4))
    K[:, 0, 0] = m[:, 0, 0] - m[:, 1, 1] - m[:, 2, 2]
    K[:, 1, 1] = m[:, 1, 1] - m[:, 0, 0] - m[:, 2, 2]
    K[:, 2, 2] = m[:, 2, 2] - m[:, 0, 0] - m[:, 1, 1]
    K[:, 3, 3] = m[:, 0, 0] + m[:, 1, 1] + m[:, 2, 2]
    K[:, 0, 1] = K[:, 1, 0] = m[:, 0, 1] + m[:, 1, 0]
    K[:, 0, 2] = K[:, 2, 0] = m[:, 0, 2] + m[:, 2, 0]
    K[:, 1, 2] = K[:, 2, 1] = m[:, 1, 2] + m[:, 2, 1]
    K[:, 0, 3] = K[:, 3, 0] = m[:, 2, 1] - m[:, 1, 2]
    K[:, 1, 3] = K[:, 3, 1] = m[:, 0, 2] - m[:, 2, 0]
    K[:, 2, 3] = K[:, 3, 2] = m[:, 1, 0] - m[:, 0, 1]
    q = np.linalg.eigh(K / 3.0)[1][:, :, -1]
    q *= np.where(q[:, 3:] < 0, -1.0, 1.0)
    return q.reshape(R.shape[:-2] + (4,))

def rot(q):
    x, y, z, w = np.moveaxis(q, -1, 0)
    return np.stack([np.stack([1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)], -1),
                     np.stack([2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)], -1),
                     np.stack([2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)], -1)], -2)

Q = np.round(quat(L) * 32767).astype(np.int16)                 # [F,77,4], cut to x, y, z below
# Joints whose rotation never changes are stored once. Kimodo generates no finger motion: it fills
# the fingers from a fixed relaxed pose, so they all land here.
moving = np.array([j for j in range(NJ) if np.abs(L[:, j] - L[0, j]).max() > 1e-5])
still = [names[j] for j in range(NJ) if j not in moving]
off = np.where(parent[:, None] >= 0, tpose - tpose[np.maximum(parent, 0)], bind[0, :3, 3][None])

# Check: decode what the header holds and compare with Kimodo's own joint positions.
def fk(q, rootp):
    G = np.zeros((len(q), NJ, 3, 3)); P = np.zeros((len(q), NJ, 3))
    R = rot(q)
    for j in range(NJ):
        p = parent[j]
        if p < 0: G[:, j] = R[:, j]; P[:, j] = rootp
        else:
            G[:, j] = G[:, p] @ R[:, j]
            P[:, j] = P[:, p] + np.einsum("fab,b->fa", G[:, p], off[j])
    return G, P
# Only x, y, z are stored: w >= 0, so the game rebuilds it as sqrt(1 - x^2 - y^2 - z^2).
def unpack(q3):
    v = q3.astype(np.float64) / 32767.0
    return np.concatenate([v, np.sqrt(np.maximum(0.0, 1.0 - (v * v).sum(-1, keepdims=True)))], -1)
Q = Q[..., :3]
Qd = np.repeat(Q[:1], NF, 0); Qd[:, moving] = Q[:, moving]
G, P = fk(unpack(Qd), root)
fk_err = np.abs(P - ref).max()
assert fk_err < 0.002, fk_err
# The jump's flight frames. The game's capsule already rises and falls, so the hips keep only what
# they do relative to a ballistic arc of the clip's own flight time. Kimodo's flight is not exactly
# ballistic, so the arc is cut where it would push the lowest foot joint under the ground.
jf = clip_first[2] + np.arange(JUMP_LAND - JUMP_LIFT + 1)
foot = [j for j in range(NJ) if "Foot" in names[j] or "Toe" in names[j]]
clear = ref[jf][:, foot, 1].min(1) - ref[jf[0], foot, 1].min()
u = np.linspace(0.0, 1.0, len(jf))
arc = 4.0 * (9.81 * ((JUMP_LAND - JUMP_LIFT) / 30.0) ** 2 / 8.0) * u * (1.0 - u)
root[jf, 1] -= np.clip(np.minimum(arc, clear), 0.0, None)
# T-pose: identity rotations, Hips at its bind position.
Gt, Pt = fk(np.tile(np.array([0.0, 0.0, 0.0, 1.0]), (1, NJ, 1)), off[0][None])
A = np.concatenate([Gt[0], Pt[0][:, :, None]], 2) @ inv_bind    # [77,3,4]
Vt = np.einsum("vk,vkab,vb->va", w4, A[j4], np.c_[V, np.ones(len(V))])

def arr(t, name, a, fmt):
    return f"static const {t} {name}[{a.size}] = {{{','.join(fmt(x) for x in a.ravel())}}};\n"
def f(x):
    s = f"{x:.5g}"
    return s + ("f" if "." in s or "e" in s else ".f")
i = lambda x: str(int(x))
out = ["// Generated by bake_soma77.py. Do not edit.\n",
       "// Joints, in order: " + " ".join(f"{k}:{n}" for k, n in enumerate(names)) + "\n",
       f"#define SOMA77_NV {len(V)}\n#define SOMA77_NI {ib.size}\n#define SOMA77_NJ {NJ}\n",
       f"#define SOMA77_NF {NF}\n#define SOMA77_NA {len(moving)}\n#define SOMA77_FPS 30\n",
       "".join(f"#define SOMA77_CLIP_{n} {k}\n" for k, (n, *_) in enumerate(CLIPS)),
       f"#define SOMA77_JUMP_LAND {JUMP_LAND - JUMP_LIFT}\n#define SOMA77_WALK_STRIDE {f(WALK_STRIDE)}\n#define SOMA77_UPHILL_STRIDE {f(UPHILL_STRIDE)}\n#define SOMA77_CROUCH_STRIDE {f(CROUCH_STRIDE)}\n",
       f"#define SOMA77_KNIFE_SWIPE {KNIFE_MARKS[1]}\n#define SOMA77_KNIFE_THROW {KNIFE_MARKS[2]}\n#define SOMA77_RIGHT_SHOULDER {names.index('RightShoulder')}\n",
       arr("unsigned short", "soma77_clip_first", clip_first, i), arr("unsigned short", "soma77_clip_frames", clip_frames, i),
       arr("float", "soma77_pos", V, f), arr("unsigned char", "soma77_joint", j4, i),
       arr("float", "soma77_weight", w4, f), arr("unsigned short", "soma77_index", ib, i),
       arr("signed char", "soma77_parent", parent, i), arr("unsigned char", "soma77_foot", np.array(foot), i), arr("float", "soma77_offset", off, f),
       arr("float", "soma77_inv_bind", inv_bind[:, :3, :], lambda x: f"{x:.7g}" + ("f" if "." in f"{x:.7g}" or "e" in f"{x:.7g}" else ".f")),
       arr("unsigned char", "soma77_anim_joint", moving, i), arr("short", "soma77_still_q", Q[0], i),
       arr("float", "soma77_anim_root", root, f), arr("short", "soma77_anim_q", Q[:, moving], i)]
open("src/soma77_data.h", "w").write("".join(out))
print(f"verts {len(V)} tris {len(ib)} joints {NJ} frames {NF} {dict(zip([c[0] for c in CLIPS], clip_frames.tolist()))} animated joints {len(moving)}")
print(f"jump flight: arc peak {arc.max():.3f} m, removed peak {(np.minimum(arc, clear)).max():.3f} m, hips y {root[jf, 1].round(2)}")
print(f"folded source joints ({len(folded)}): {' '.join(folded)}")
print(f"static in clip ({len(still)}): {' '.join(still)}")
print(f"bind joint mismatch usd vs kimodo {bind_err * 1000:.2f} mm; fk error vs posed_joints {fk_err * 1000:.2f} mm")
print(f"influences per vertex max {used.max()}, verts over 4: {(used > 4).sum()}, max weight dropped {dropped.max():.4f}")
print(f"joints with no vertex weight: {' '.join(names[j] for j in range(NJ) if not (W[:, j] > 0).any())}")
print(f"t-pose bbox min {Vt.min(0).round(3)} max {Vt.max(0).round(3)}; wrists y {Pt[0][[names.index('LeftHand'), names.index('RightHand')], 1].round(3)}")
