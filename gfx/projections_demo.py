#!/usr/bin/env python3
"""Side-by-side 3D->2D projections of a unit cube wireframe.

Pure stdlib. Outputs projections.svg next to this script.
World convention: y up, z away from viewer (into screen). Camera at z < -2.
"""
import math
import os

V = [
    ( 1,  1, -1), (-1,  1, -1), (-1, -1, -1), ( 1, -1, -1),
    ( 1,  1,  1), (-1,  1,  1), (-1, -1,  1), ( 1, -1,  1),
]
E = [
    (0,1),(1,2),(2,3),(3,0),
    (4,5),(5,6),(6,7),(7,4),
    (0,4),(1,5),(2,6),(3,7),
]

def sub_point(a, b, t):
    return (a[0]+(b[0]-a[0])*t, a[1]+(b[1]-a[1])*t, a[2]+(b[2]-a[2])*t)

def orth_screen(p, d, s):
    # d = direction from camera toward origin (into screen, normalized)
    world_up = (0.0, 1.0, 0.0)
    right = (d[1]*world_up[2] - d[2]*world_up[1],
             d[2]*world_up[0] - d[0]*world_up[2],
             d[0]*world_up[1] - d[1]*world_up[0])
    rl = math.sqrt(right[0]**2 + right[1]**2 + right[2]**2)
    right = (right[0]/rl, right[1]/rl, right[2]/rl)
    up = (right[1]*d[2] - right[2]*d[1],
          right[2]*d[0] - right[0]*d[2],
          right[0]*d[1] - right[1]*d[0])
    ul = math.sqrt(up[0]**2 + up[1]**2 + up[2]**2)
    up = (up[0]/ul, up[1]/ul, up[2]/ul)
    x = p[0]*right[0] + p[1]*right[1] + p[2]*right[2]
    y = p[0]*up[0] + p[1]*up[1] + p[2]*up[2]
    return (x*s, y*s)

def rot_iso(p):
    return orth_screen(p, (1/math.sqrt(3), 1/math.sqrt(3), 1/math.sqrt(3)), 1.0)

def proj_ortho(p, s):
    # tilted view, not axis-aligned: parallel rays, no depth cue
    d = (0.5, 0.32, 1.0)
    dl = math.sqrt(d[0]**2 + d[1]**2 + d[2]**2)
    d = (d[0]/dl, d[1]/dl, d[2]/dl)
    return orth_screen(p, d, s)

def proj_iso(p, s):
    x, y = rot_iso(p)
    return (x*s, y*s)

def proj_oblique(p, s):
    # cabinet-ish: front face true scale, depth at 45 deg, half scale
    k = 0.5 / math.sqrt(2)
    return (p[0]*s + -p[2]*k*s, p[1]*s + p[2]*k*s)

def proj_persp(p, s, d_cam=3.6, f=2.8):
    depth = p[2] + d_cam
    return (f*p[0]*s/depth, f*p[1]*s/depth)

def proj_fish(p, s, d=3.2, k=1.55):
    zc = p[2] + d
    ang = math.atan2(math.sqrt(p[0]**2 + p[1]**2), zc)
    r = math.tan(ang*k) * s * 1.0
    nx = p[0] / math.sqrt(p[0]**2 + p[1]**2 + 1e-9)
    ny = p[1] / math.sqrt(p[0]**2 + p[1]**2 + 1e-9)
    return (nx*r, ny*r)

PANELS = [
    ("ortho",  "Orthographic", "parallel rays, no depth cue"),
    ("iso",    "Isometric",    "orthographic, camera 35.26 deg down"),
    ("oblique","Oblique",      "front face true, depth at 45 deg"),
    ("persp",  "Perspective",  "camera at a point, divide by depth"),
    ("fish",   "Fish-eye",     "angular field, edges stretch outward"),
]

PROJS = {
    "ortho": proj_ortho, "iso": proj_iso, "oblique": proj_oblique,
    "persp": proj_persp, "fish": proj_fish,
}

S = 78.0
W, H = 1180, 520
PANEL_W = W // len(PANELS)

def svg():
    parts = [
        f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {W} {H}" font-family="Helvetica, Arial, sans-serif">',
        f'<rect width="{W}" height="{H}" fill="#151515"/>',
    ]
    for i, (kind, title, subtitle) in enumerate(PANELS):
        cx = i*PANEL_W + PANEL_W/2
        cy = 252
        proj = PROJS[kind]
        pts = [(cx + proj(v, S)[0], cy - proj(v, S)[1]) for v in V]
        edges = sorted(E, key=lambda e: -(V[e[0]][2] + V[e[1]][2]) / 2.0)
        for e in edges:
            a, b = V[e[0]], V[e[1]]
            z = (a[2] + b[2]) / 2.0
            near = z < 0.0
            stroke = "#e6e6e6" if near else "#6f6f6f"
            sw = 2.7 if near else 1.5
            alpha = 1.0 if near else 0.55
            if kind == "fish":
                samples = []
                for t in [j/28.0 for j in range(29)]:
                    p = sub_point(a, b, t)
                    sp = proj(p, S)
                    samples.append(f"{cx + sp[0]:.1f},{cy - sp[1]:.1f}")
                parts.append(
                    f'<polyline points="{" ".join(samples)}" fill="none" '
                    f'stroke="{stroke}" stroke-width="{sw}" stroke-linecap="round" opacity="{alpha}"/>'
                )
            else:
                p0, p1 = pts[e[0]], pts[e[1]]
                parts.append(
                    f'<line x1="{p0[0]:.1f}" y1="{p0[1]:.1f}" x2="{p1[0]:.1f}" y2="{p1[1]:.1f}" '
                    f'stroke="{stroke}" stroke-width="{sw}" stroke-linecap="round" opacity="{alpha}"/>'
                )
        for j, p in enumerate(pts):
            col = "#ffd166" if V[j][2] < 0 else "#7dd3fc"
            parts.append(f'<circle cx="{p[0]:.1f}" cy="{p[1]:.1f}" r="3.4" fill="{col}" stroke="#111" stroke-width="1.5"/>')
        parts.append(f'<text x="{cx}" y="{H-66}" text-anchor="middle" font-size="25" font-weight="700" fill="#e6e6e6">{title}</text>')
        parts.append(f'<text x="{cx}" y="{H-40}" text-anchor="middle" font-size="12" fill="#9aa0a6">{subtitle}</text>')
        parts.append(f'<text x="{cx}" y="20" text-anchor="middle" font-size="11" fill="#5b5b5b">z+ away from viewer</text>')
        if i < len(PANELS) - 1:
            parts.append(f'<line x1="{(i+1)*PANEL_W}" y1="14" x2="{(i+1)*PANEL_W}" y2="{H-14}" stroke="#2b2b2b" stroke-width="1"/>')
    return "\n".join(parts) + "\n</svg>"

if __name__ == "__main__":
    out = os.path.join(os.path.dirname(os.path.abspath(__file__)), "projections.svg")
    with open(out, "w") as f:
        f.write(svg())
    print(out)
