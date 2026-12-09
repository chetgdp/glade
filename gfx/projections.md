# 3D -> 2D projections (reference)

Source: `projections_demo.py` in this folder. Rendered output: `projections.svg`.
Regenerate: `./projections_demo.py` (pure Python stdlib, writes `projections.svg`).

World convention used everywhere:
- y is up, z is away from the viewer (into the screen), x is right.
- Camera sits at z = -d looking along +z. Points with z < 0 are nearer the viewer.
- A screen point is a pair (x, y) in pixels after scaling by `s`. In SVG, screen y is
  flipped (SVG y grows downward), so the code returns (x*s, y*s) and adds `cy - y` at draw time.

Five projections, fed with the same unit cube (8 corners, 12 edges):

## Orthographic
Parallel rays projected onto the camera plane. No depth cue; near and far faces are
identical in size.

- Function: `proj_ortho(p, s)`
- Math: `orth_screen(p, d, s)` with `d = normalize(0.5, 0.32, 1.0)`
  - `right = normalize(cross(d, world_up))`, `world_up = (0, 1, 0)`
  - `up = normalize(cross(right, d))` (triple-product frame, screen y grows up)
  - `screen = (dot(p, right) * s, dot(p, up) * s)`
- Caller passes the camera direction `d`. Tilt is a property of `d`, not of the function.

## Isometric
Orthographic with the camera looking exactly along the (1,1,1) diagonal. The three
axis directions project to 120 degrees apart; the silhouette is a hexagon.

- Function: `proj_iso(p, s)`
- Math: `rot_iso(p)`, which is `orth_screen(p, (1,1,1)/sqrt(3), 1.0)` then scaled by `s`.
- Isometric is a special case of `orth_screen`, not a separate implementation.

## Oblique
Front face kept true (left-right, top-bottom); depth runs at 45 degrees at reduced
scale (cabinet convention: half scale). Not a physical camera.

- Function: `proj_oblique(p, s)`
- Math:
  ```
  k = 0.5 / sqrt(2)
  screen = (x * s - z * k * s,  y * s + z * k * s)
  ```
- Points with larger z move up-right, giving a "depth" reading without true convergence.

## Perspective
Physical camera at a point. The screen size of a 3D object shrinks as it recedes.

- Function: `proj_persp(p, s, d_cam=3.6, f=2.8)`
- Math:
  ```
  depth = z + d_cam          # distance of point from camera at z = -d_cam
  screen = (f * x * s / depth,  f * y * s / depth)
  ```
- `f` is the focal length in screen units; `d_cam` is camera distance from the cube.
- Lower `depth` means larger projected size - this is the main depth cue.

## Fish-eye
Angular field. Distance is ignored; what matters is angle from the view axis. Edges
bow outward (barrel distortion), unlike perspective where straight 3D edges stay straight.

- Function: `proj_fish(p, s, d=3.2, k=1.55)`
- Math (camera at z = -d, direction +z):
  ```
  zc  = z + d
  ang = atan2(sqrt(x*x + y*y), zc)
  r   = tan(ang * k) * s
  n   = (x, y) / sqrt(x*x + y*y + eps)
  screen = (n.x * r, n.y * r)
  ```
- `k` is the distortion strength: larger k stretches edges more. A straight 3D edge
  is no longer a straight 2D line, so edges must be drawn as subdivided polylines
  (`sub_point` + `proj_fish`, 28 segments) rather than two-point lines.

## Shared helpers

- `orth_screen(p, d, s)` - orthographic core used by orthographic and isometric.
  Builds the view frame from `d` via cross products; `screen = (dot(p,right)*s, dot(p,up)*s)`.
- `rot_iso(p)` - convenience alias for the isometric frame (`d = (1,1,1)/sqrt(3)`).
- `sub_point(a, b, t)` - linear interpolation between 3D points; used by fish-eye
  edge subdivision.
- `svg()` - assembles the 5 panels, fans out vertices, draws edges back-to-front
  (larger z = farther = drawn first), labels each panel, and writes `projections.svg`.

## How to implement this in a game

1. Pick a projection per feature. Orthographic/isometric for stylized 2.5D;
   perspective for the main 3D view; reject fish-eye unless it is a deliberate effect.
2. Choose one convention and keep it: world axis (y up, z away), camera distance, and
   focal length. Everything else derives from that.
3. For the main 3D view, use `orth_screen` only for UI and orthographic passes.
   The camera projection uses the perspective formula or a GPU equivalent
   (screen = clip / w, then divide by w).
4. Draw order is back-to-front (largest z first). Sorting by depth per object works
   for this demo; real games use depth buffers.
5. If you add a projection not listed here, add a `PANELS` row (`kind`, `title`,
   `subtitle`) and a `PROJS` entry, and add the label line in the docs for the
   future reader.
