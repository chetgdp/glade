# Writes src/soma77_data.h: the SOMA xlo body mesh bound to the 77 joints of Kimodo's SOMASkeleton77,
# the inverse bind matrices, the joint tree and one Kimodo clip.
#
#   uv run --no-project --python 3.12 --with numpy --with usd-core --with torch \
#       python bake_soma77.py [soma_dir] [kimodo_repo] [clip.npz]
#
# Sources:
#   soma_dir/SOMA_template_rig.usda   c_skin_xlo: 612 vertices in the bind (A) pose, cm, weights on
#                                     110 joints = Root + the 77 + 32 twist joints.
#   kimodo_repo/kimodo/skeleton/definitions.py           the 77 joint names, order and parents.
#   kimodo_repo/kimodo/assets/skeletons/somaskel77/      joints.p (T-pose joint positions, m, Hips at 0),
#                                                        skin_standard.npz (bind_rig_transform).
#   clip.npz                          Kimodo output: local_rot_mats [F,77,3,3], root_positions [F,3].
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
clip = sys.argv[3] if len(sys.argv) > 3 else f"{soma}/kimodo/dance1.npz"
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

# The clip.
d = np.load(clip)
L = d["local_rot_mats"].astype(np.float64)
root = d["root_positions"].astype(np.float64)
NF = len(L)
assert L.shape[1:] == (NJ, 3, 3)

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
# Play in place: the clip starts over the feet; its travel stays in the root track.
root = root - np.array([root[0, 0], 0.0, root[0, 2]])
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
ref = d["posed_joints"].astype(np.float64)
ref = ref - np.array([ref[0, 0, 0], 0.0, ref[0, 0, 2]])
fk_err = np.abs(P - ref).max()
assert fk_err < 0.002, fk_err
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
       arr("float", "soma77_pos", V, f), arr("unsigned char", "soma77_joint", j4, i),
       arr("float", "soma77_weight", w4, f), arr("unsigned short", "soma77_index", ib, i),
       arr("signed char", "soma77_parent", parent, i), arr("float", "soma77_offset", off, f),
       arr("float", "soma77_inv_bind", inv_bind[:, :3, :], lambda x: f"{x:.7g}" + ("f" if "." in f"{x:.7g}" or "e" in f"{x:.7g}" else ".f")),
       arr("unsigned char", "soma77_anim_joint", moving, i), arr("short", "soma77_still_q", Q[0], i),
       arr("float", "soma77_anim_root", root, f), arr("short", "soma77_anim_q", Q[:, moving], i)]
open("src/soma77_data.h", "w").write("".join(out))
print(f"verts {len(V)} tris {len(ib)} joints {NJ} frames {NF} animated joints {len(moving)}")
print(f"folded source joints ({len(folded)}): {' '.join(folded)}")
print(f"static in clip ({len(still)}): {' '.join(still)}")
print(f"bind joint mismatch usd vs kimodo {bind_err * 1000:.2f} mm; fk error vs posed_joints {fk_err * 1000:.2f} mm")
print(f"influences per vertex max {used.max()}, verts over 4: {(used > 4).sum()}, max weight dropped {dropped.max():.4f}")
print(f"joints with no vertex weight: {' '.join(names[j] for j in range(NJ) if not (W[:, j] > 0).any())}")
print(f"t-pose bbox min {Vt.min(0).round(3)} max {Vt.max(0).round(3)}; wrists y {Pt[0][[names.index('LeftHand'), names.index('RightHand')], 1].round(3)}")
