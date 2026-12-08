# PS2-scale ray-traced lighting test: working document
## Purpose
Test one graphics aesthetic: PS2 / original Xbox era meshes (2000-2006: low poly, flat colour, no textures) lit with lighting far beyond what that hardware could do, ray traced per pixel in GLSL ES 3.00 on WebGL2. The bet: if lighting is excellent, mesh fidelity can stay low and the result still reads as high quality.

The project is `raytrace_ps2_test/`. Steps 1-4 of the original plan are built. The next phase is performance: make the BVH-traced bounce cheap enough to run at 120-240 Hz on this machine, before steps 5-8 add more work per pixel.

## Hard constraints from the user
- Crisp: no temporal accumulation, no TAA, no history buffers. Everything a frame shows comes from that frame.
- raylib 6.2 + C, WebGL2, GLSL ES 3.00 shaders in `src/shaders/`, compiled in with `#embed`. Packed by Histos into one offline HTML file.
- Open builds with plain `open <file>` (default browser). Never Chrome.
- Never render on the CPU (SwiftShader, `--use-angle=swiftshader`, `--disable-gpu`): it overheats the laptop. This is what the verify scripts removed in commit `c60084c` did.
- No verify scripts committed to the repo. Measurement commands live in this document and in `/tmp` only.
- One change per approval. Explain what each step does and why: the user wants to learn the techniques.
- New tunables in `default.h` with `[doc]`/`[derived]`/`[chosen]` tags; the value lives only in `default.h`.
- Follow `rule://doe` (`~/Code/harness/DOE.md`). Assurance level AL6 by worst credible defect (broken frame or crashed tab), held to AL5 because the build is published.
- Target hardware: this machine only (Apple M5 Pro, 240 Hz display).

## Current state
The project is committed in `c762da1`. The timer fallback and `?novsync` measurement mode (below) are uncommitted.

The transformation as built:
```text
SceneSpec preset -> generate.c (triangles + collision boxes) -> bvh.c binned SAH build (CPU)
  -> node texture (wide nodes) + triangle texture (RGBA32F) -> trace.fs walk
  -> lit.fs: sun shadow ray per pixel + N bounce rays at 1/div resolution -> blur.fs -> upsample -> frame
```

| File | Role |
|---|---|
| `src/generate.c` | Deterministic procedural town from a `SceneSpec`; fills `World.tris` and the collision boxes |
| `src/bvh.c` | Binned SAH build (12 bins, leaf 4, depth cap 32); upload as two RGBA32F textures 4096 wide |
| `src/noise.c` | 64x64 blue noise by void-and-cluster at startup |
| `src/shaders/trace.fs` | `occluded()` (any hit) and `closest_hit()`; brute force path for scene 1 |
| `src/shaders/lit.fs` | World shading: sun, traced shadow, traced bounce, half-target write/read, fog |
| `src/shaders/blur.fs` | Separable edge-aware blur, view-distance weights only |
| `src/perf.c` | HUD: fps, avg/worst frame, 1% low, GPU ms via `EXT_disjoint_timer_query_webgl2`, 240-frame graph |

GPU data layout:
- Node texture: one entry per inner node, 4 texels = both children's boxes: `(L.lo, L.ref) (L.hi, L.count) (R.lo, R.ref) (R.hi, R.count)`. `count > 0`: leaf, `ref` = first triangle. `count == 0`: inner, `ref` = its entry. Entry 0 is the root. Leaves are tested from their parent and never pushed.
- Triangle texture: 3 texels per triangle in leaf order: `(v0, alb.r) (e1, alb.g) (e2, alb.b)`.

Keys:

| Key | Effect |
|---|---|
| 1-4 | Scene preset: 972 / 15,000 / 59,972 / 119,996 triangles |
| T | Shadows: BVH, brute force (scene 1 only), off |
| R | Bounce rays: 1, 2, 4, 8, 16, 32, 64 |
| B | Bounce on/off |
| H | Bounce resolution: full, half, quarter |
| N | Blur on/off |
| G | Blue noise on/off (also jitters elevation strata) |
| K | Bounce-hit shadow ray on 1 in 1, 2, 4, 8, 16, 32 hits (weighted, so only grain changes) |

Defaults: scene 4, BVH, 16 rays, half res, blur on, blue noise off.

## What is measured
All numbers: headless Brave, Metal, 960x540, spawn view, scene 4 (119,996 triangles) unless stated. Virtual-time runs, so fps is meaningless; GPU ms is the reading.

| Configuration | GPU ms |
|---|---|
| Step 2: raster only, flat colour | 0.61 |
| Step 3: + BVH sun shadow per pixel | 1.90 |
| Step 4: + bounce, 16 rays, half res, blur | 58.1 |
| Step 4 with the bounce-hit shadow ray removed (experiment, reverted) | 48.7 |

- BVH at scene 4: 72,765 nodes, depth 26, CPU build 57-59 ms in the browser.
- So of 58 ms, ~10 ms is the shadow ray from each bounce hit and ~46 ms is the bounce `closest_hit` walk.
- The wide-node traversal (current code) measures 45.2 ms in Firefox (ledger below). Not comparable with the Brave 58.1 ms: browser and timing method both changed.

Visual comparison, user's judgement (scene 1, equal total rays):

| Bounce res | Rays | Look |
|---|---|---|
| full | 1 | Crispest; pronounced dot noise |
| half | 2 | Best looking overall |
| quarter | 4 | Smooth, blocky at contact shading |

The user wants half res, 2 rays considered as the target look, but only after the optimisation passes.

## Measurement method
Headless Brave stopped producing any output at 15:48 on 2026-12-07, even for a plain HTML page, with or without the GPU, sandbox, or a fresh profile, and after a Brave restart. It hangs until killed (exit 15 = the timeout's SIGTERM). Cause unknown. Do not spend time on it unless the user asks.

Use Firefox headless driven by geckodriver over WebDriver. It renders on the real GPU: it reports `ANGLE Metal Renderer: Apple M5 Pro` once fingerprint masking is off.

Capture one build (save as `/tmp/capture_firefox.sh`, run with `nix shell nixpkgs#geckodriver -c /tmp/capture_firefox.sh <abs.html> <out.png> [wait_s]`):
```bash
#!/bin/bash
set -e
P=4444; D=$(mktemp -d)
cat > "$D/user.js" <<'PREFS'
user_pref("privacy.resistFingerprinting", false);
user_pref("webgl.sanitize-unmasked-renderer", false);
user_pref("webgl.enable-privileged-extensions", true);
PREFS
geckodriver --port $P --binary /Applications/Firefox.app/Contents/MacOS/firefox >/tmp/gd.log 2>&1 & GD=$!
trap 'kill $GD 2>/dev/null' EXIT
sleep 2
J='Content-Type: application/json'
SID=$(curl -s -H "$J" -XPOST 127.0.0.1:$P/session -d "{\"capabilities\":{\"alwaysMatch\":{\"moz:firefoxOptions\":{\"args\":[\"-headless\",\"-profile\",\"$D\"]}}}}" | jq -r .value.sessionId)
curl -s -H "$J" -XPOST 127.0.0.1:$P/session/$SID/window/rect -d '{"width":960,"height":540}' >/dev/null
curl -s -H "$J" -XPOST 127.0.0.1:$P/session/$SID/url -d "{\"url\":\"file://$1\"}" >/dev/null
sleep "${3:-3}"
curl -s 127.0.0.1:$P/session/$SID/screenshot | jq -r .value | base64 -d > "$2"
curl -s -XDELETE 127.0.0.1:$P/session/$SID >/dev/null
```
Notes:
- Use `127.0.0.1`, not `localhost`, and send the JSON content type; both failures return empty bodies silently.
- Before trusting any number, confirm the renderer with `WEBGL_debug_renderer_info` through `/session/$SID/execute/sync`. If it ever says SwiftShader or llvmpipe, stop.
- `macOS screencapture` fails from this terminal (no Screen Recording permission).

GPU timing in Firefox, solved:
- Firefox hides timer queries unless `webgl.enable-privileged-extensions` is true (set in the capture profile above only). It then exposes `EXT_disjoint_timer_query` (the WebGL1 name) on WebGL2; `perf.c` falls back to it with the same enums.
- Open the page with `?novsync` for measurement. The main loop then runs on `setTimeout(0)` and calls `glFinish` after each frame. Without the finish, the CPU queues frames ahead of the GPU and timer queries include queue wait (seen: 736 ms GPU vs 119 ms frame). Without `?novsync`, Firefox under vsync also read GPU above frame time (98-110 ms vs 53-56 ms); do not use those numbers. Vsync stays the default because `glFinish` costs play frame rate (52.8 FPS with it vs 67.4 FPS under vsync, headless).
- Under `?novsync`, frame time sits 4-5 ms above GPU time. Cause unverified (CPU and compositor time is the hypothesis).

To vary a configuration for a capture without touching keys: copy `src/default.h` aside, edit `DEFAULT_SCENE_PRESET`, `.ray_step`, `.bounce_div`, `.blue_noise`, build, copy the HTML to `/tmp/<tag>.html`, restore `default.h`, rebuild. Always restore.

## Performance phase
### Method
- Fixed benchmark view: spawn point, scene 4, 960x540. Primary configuration: half res, 16 rays, blur on. Also record half res 2 rays (target look) and 64 rays (stress).
- Report GPU ms as the mean over at least 2 s after a 2 s warm-up, plus the worst frame. Same window size every run.
- Keep a ledger table in this document: change, configuration, GPU ms before, GPU ms after, kept or reverted. A change is kept only if it is faster beyond run-to-run noise (measure noise first: 3 runs of the same build) and the image is unchanged, or the user accepts the difference.
- Check correctness after each traversal change: scene 1 with T = BVH vs brute force must show identical shadows.
- One change per approval. Explain the technique before applying it.

### Ledger
Firefox headless, `?novsync`, spawn view, scene 4, 960x540, HUD GPU ms read from a screenshot 8 s after load.

| Change | Configuration | GPU ms before | GPU ms after | Result |
|---|---|---|---|---|
| Noise floor: 3 runs, wide-node traversal | half res, 16 rays, blur on | n/a | 46.33, 45.68, 43.55 (mean 45.2, range 2.8) | Baseline |
| Pass 2: bounce-hit shadow ray length cap (uncapped / 80 / 40 / 20 m), 3 runs each | half res, 16 rays, blur on | 45.0 uncapped (46.91, 44.49, 43.62) | 80 m 45.1, 40 m 44.5, 20 m 42.7 | Reverted: 80/40 m inside noise; 20 m -2.3 ms but visibly shifts the ground bounce (RMSE 0.066 vs 0 run-to-run) |
| Cost split (temporary builds, reverted): bounce-hit shadow ray removed | half res, 16 rays, blur on | 45.2 | 23.49, 23.47, 23.08 (mean 23.3) | Measurement only: the bounce-hit shadow ray costs ~22 ms |
| Cost split (temporary build, reverted): bounce off | as above, `.bounce = 0` | 45.2 | 2.06, 2.15, 2.10 (mean 2.1) | Measurement only: bounce `closest_hit` walk ~21 ms, raster + sun shadow ~2 ms |
| Pass 2b: bounce-hit shadow ray on 1 in K hits, weight K (Russian roulette), K = 1 / 2 / 4, 3 runs each | half res, 16 rays, blur on | K=1: 40.50, 40.63, 40.49 (mean 40.5) | K=2: 35.6; K=4: 31.3 | Pending user judgement: K=4 -9.2 ms, visible speckle grain on the ground (RMSE 0.028 vs K=1; K=2 0.015). K=1 image identical to the 45.2 ms baseline yet 4.7 ms faster: drift between sessions exceeds the in-session noise, so compare only within one session |
| BVH build: SAH over all 3 axes, 32 bins, leaf 2 (hill-climb agent, A/B in one session) | half res, 16 rays, blur on, K=1 | 45.30 | 29.59 | Kept: RMSE 0. Build 35 -> 100 ms, nodes 72,765 -> 125,739, depth 26 -> 25. Rejected: SAH traversal cost 1 (noise), leaf 1 (-0.6 ms, build 128 ms), 64 bins (+0.5 ms) |
| Node data: half-float 2-texel nodes, 3-texel nodes, depth-first order, centred half floats | as above | ~29.5 | best -0.5 ms (2-texel) | All reverted: under the 1 ms bar or slower; node fetch bytes are not the limit |
| Traversal: drop the float t stack in closest_hit; BVH_STACK / BVH_MAX_DEPTH 32 -> 26 | as above | 29.44 | 23.59 | Kept: RMSE 0; scene 1 BVH = brute force. Fresh split before: bounce shadow ~12.6 ms, bounce closest_hit ~14.9 ms. Rejected: t-first triangle test, shared stack (+3.2), packed 16-bit stack (+1.6), stack 20, no bound checks, nearer leaf first (+2.2) |
| Depth prepass: world depth with an empty fragment shader, then lit shading with depth EQUAL (half bounce pass and full pass); lit.fs compiled once per pass (LIT_MODE define) | as above | 23.22, 23.50, 24.09 | 13.32, 13.64, 13.29 | Kept: RMSE 0, -10.2 ms. The tracing shader ran once per overlapping fragment in draw order; now once per pixel. Rejected: one global stack (+2.1), one walk call site for bounce and shadow ray (+0.9), split bounce into a closest_hit MRT pass and a shadow pass (no gain once overdraw is removed) |

Changes smaller than ~3 ms at this configuration are inside the noise.

### Passes, in expected payoff order (all unmeasured)
1. Done: noise floor measured (ledger). The comparison against the 58.1 ms Brave baseline was not possible; to show the wide-node gain, measure the pre-rewrite traversal with the Firefox method.
2. Done, reverted (ledger). A length cap saves at most ~2 ms; the bounce-hit shadow ray is not where most of the cost is. Untried: trace it for a subset of rays.
3. Bounce ray length cap (e.g. 40 m, a `[chosen]` tunable). Far hits contribute little after fog; a cap lets `closest_hit` cull distant boxes. Misses beyond the cap return sky.
4. BVH build tuning: bins 12 -> 16/32, leaf size 2/4/8, SAH traversal/intersection cost ratio. Depth 26 suggests imbalance. Re-measure GPU ms and build ms.
5. Node boxes in half floats (RGBA16F, rounded outward) to halve node bandwidth.
6. Triangle test: precomputed data to reduce ALU (e.g. Woop-style transform), if profiling shows triangle tests dominate.
7. Only after the above: revisit the target look (half res, 2 rays, blue noise) and then the original steps 5-8.

## Remaining original plan (after performance)
5. Edge-aware blur that uses normals as well as distance (add a second target or pack the normal).
6. Importance sampling, then spatial ReSTIR. Measure grain at equal GPU time.
7. Emissive surfaces as lights.
8. Moving objects: per-object BVH plus a per-frame top-level BVH over their transforms.

## Known issues
- The collision list is full at scenes 3-4 (512 of 512). Some solid props have no collider.
- The ground is pale and washes out toward white.
- The bottom ~80 px of the 960x540 screenshot shows the clear colour instead of ground. Cause not investigated.
- `raylib_3D_test/src/scene.h` has an uncommitted change from before this project; it was copied into the scaffold as is.

## Glossary
- **Ray tracing in a shader**: each pixel's shader computes where a line from a point in a direction hits the scene, by maths on the scene data.
- **Bounce light / indirect light**: light that reaches a surface after reflecting off another surface.
- **Cosine-weighted rays**: more rays near the surface normal, where light contributes most.
- **BVH (bounding volume hierarchy)**: a tree of boxes around groups of triangles. A ray skips every group whose box it misses.
- **SAH (surface area heuristic)**: build rule that splits where the expected ray cost, by box surface area times triangle count, is lowest.
- **Blue noise**: random values with no low-frequency clumps; grain looks even and fine instead of blotchy.
- **Importance sampling**: aiming rays where light is likely to come from.
- **ReSTIR**: pixels share their best light samples with neighbours. Only the spatial form fits the no-history rule.
- **Edge-aware blur**: averaging a pixel with its neighbours only where they lie on the same surface.
