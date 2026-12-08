# PS2-scale ray-traced lighting test: working document
## Purpose
Test one graphics aesthetic: PS2 / original Xbox era meshes (2000-2006: low poly, flat colour, no textures) lit with lighting far beyond what that hardware could do, ray traced per pixel in GLSL ES 3.00 on WebGL2. The bet: if lighting is excellent, mesh fidelity can stay low and the result still reads as high quality.

The project is `raytrace_ps2_test/`. The scene, BVH shadows, one-bounce GI and its filters are built, the performance phase is done (45.3 -> 13.4 GPU ms at 16 rays, image unchanged; see the ledger), and the bounce has filter, noise and path-trace modes. Next: the work list below, starting at item 1.

## Hard constraints from the user
- raylib 6.2 + C, WebGL2, GLSL ES 3.00 shaders in `src/shaders/`, compiled in with `#embed`. Packed by Histos into one offline HTML file.
- Never render on the CPU (SwiftShader, `--use-angle=swiftshader`, `--disable-gpu`): it overheats the laptop. This is what the verify scripts removed in commit `c60084c` did.
- Measurement and capture scripts live in `raytrace_ps2_test/measurement/`, which is gitignored; their outputs go to `measurement/out/`. They are never committed. The script text below is the copy for a fresh clone.
- New tunables in `default.h` with `[doc]`/`[derived]`/`[chosen]` tags; the value lives only in `default.h`.
- Follow `rule://doe` (`~/Code/harness/DOE.md`). Assurance level AL6 by worst credible defect (broken frame or crashed tab).
- Target hardware: general consumer level hardware.

## Current state
Committed through `16ec488` (a-trous and SVGF filters, path tracing, noise modes, full-res filtering, new defaults, work list). Earlier: `087f99f` (speedups) and `bf540ab` (Pages publish). The working tree is clean.

The transformation as built:
```text
SceneSpec preset -> generate.c (triangles + collision boxes) -> bvh.c binned SAH build (CPU)
  -> node texture (wide nodes) + triangle texture (RGBA32F) -> trace.fs walk
  -> lit.fs: sun shadow ray per pixel + N bounce rays at 1/div resolution -> blur.fs / atrous.fs / SVGF (temporal.fs + atrous.fs) -> upsample -> frame
```

| File | Role |
|---|---|
| `src/generate.c` | Deterministic procedural town from a `SceneSpec`; fills `World.tris` and the collision boxes |
| `src/bvh.c` | Binned SAH build over all 3 axes (32 bins, leaf 2, depth cap 26; `BVH_*` in `scene.h`); upload as two RGBA32F textures 4096 wide |
| `src/noise.c` | 64x64 void-and-cluster maps at startup: the legacy blue map plus two independent rank maps for the shifted Hammersley mode (~75 ms) |
| `src/shaders/trace.fs` | `occluded()` (any hit) and `closest_hit()`; brute force path for scene 1 |
| `src/shaders/lit.fs` | World shading: sun, traced shadow, one-bounce or path-traced bounce, half-target write/read, fog |
| `src/shaders/blur.fs` | Separable edge-aware blur, view-distance weights only |
| `src/shaders/atrous.fs` | Edge-avoiding a-trous spatial denoise of the half-res bounce, normal + depth edge stops; variance-scaled luma stop in SVGF mode |
| `src/shaders/temporal.fs` | SVGF temporal accumulation: reprojection through the previous view-projection, depth/normal disocclusion, A-SVGF firefly clamp and history rejection, luma moments |
| `src/shaders/copy.fs` | Copies the half-res normal plane aside for the next frame's reprojection test |
| `src/perf.c` | HUD: fps, avg/worst frame, 1% low, GPU ms via `EXT_disjoint_timer_query_webgl2` or `EXT_disjoint_timer_query`, 240-frame graph |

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
| N | Bounce filter: off, distance blur, a-trous denoise, SVGF (temporal accumulation + variance-guided a-trous) |
| G | Bounce noise: IGN, legacy blue map, shifted Hammersley (all jitter elevation strata) |
| K | Bounce-hit shadow ray on 1 in 1, 2, 4, 8, 16, 32 hits (weighted, so only grain changes) |
| P | Path trace: off, on; on turns each bounce into a sun shadow ray plus a cosine continuation, up to `path_max_bounces` |

Defaults: scene 4, BVH, 1 ray, bounce on, full res, blur a-trous, noise IGN, K = 1, path trace off (3 bounces when on).

## Measurement method
Headless Brave stopped producing any output at 15:48 on 2026-12-07, even for a plain HTML page, with or without the GPU, sandbox, or a fresh profile, and after a Brave restart. It hangs until killed (exit 15 = the timeout's SIGTERM). Cause unknown. Do not spend time on it unless the user asks.

Use Firefox headless driven by geckodriver over WebDriver. It renders on the real GPU: it reports `ANGLE Metal Renderer: Apple M5 Pro` once fingerprint masking is off.

Capture one build (saved as `raytrace_ps2_test/measurement/capture_firefox.sh`, run with `nix shell nixpkgs#geckodriver -c raytrace_ps2_test/measurement/capture_firefox.sh <abs.html> <out.png> [wait_s]`). The A/B timing script `measurement/ab_measure.sh <base.html> <cand.html> <tag>` sits beside it:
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

To vary a configuration for a capture without touching keys: copy `src/default.h` aside, edit `DEFAULT_SCENE_PRESET`, `.ray_step`, `.bounce_div`, `.noise_mode`, `.blur_mode`, `.bounce_shadow_stride`, `.path_trace`, build, copy the HTML to `measurement/out/<tag>.html`, restore `default.h`, rebuild. Always restore.

## Performance phase
### Method
- Fixed benchmark view: spawn point, scene 4, 960x540. Primary configuration: the defaults in `src/default.h` (listed under Keys), chosen by the user for look and frame rate. Also record half res 16 rays (comparable with the ledger history) and 64 rays (stress).
- Report GPU ms as the mean over at least 2 s after a 2 s warm-up, plus the worst frame. Same window size every run.
- Keep a ledger table in this document: change, configuration, GPU ms before, GPU ms after, kept or reverted. In this phase a change is kept only if it is faster beyond run-to-run noise (measure noise first: 3 runs of the same build) and the image is unchanged, or the user accepts the difference. Work list techniques follow the work list rule instead.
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
| Pass 2b: bounce-hit shadow ray on 1 in K hits, weight K (Russian roulette), K = 1 / 2 / 4, 3 runs each | half res, 16 rays, blur on | K=1: 40.50, 40.63, 40.49 (mean 40.5) | K=2: 35.6; K=4: 31.3 | Decided by the user: K = 1 stays the default; K kept as a quality knob on the K key. K=4 -9.2 ms, visible speckle grain on the ground (RMSE 0.028 vs K=1; K=2 0.015). K=1 image identical to the 45.2 ms baseline yet 4.7 ms faster: drift between sessions exceeds the in-session noise, so compare only within one session |
| BVH build: SAH over all 3 axes, 32 bins, leaf 2 (hill-climb agent, A/B in one session) | half res, 16 rays, blur on, K=1 | 45.30 | 29.59 | Kept: RMSE 0. Build 35 -> 100 ms, nodes 72,765 -> 125,739, depth 26 -> 25. Rejected: SAH traversal cost 1 (noise), leaf 1 (-0.6 ms, build 128 ms), 64 bins (+0.5 ms) |
| Node data: half-float 2-texel nodes, 3-texel nodes, depth-first order, centred half floats | as above | ~29.5 | best -0.5 ms (2-texel) | All reverted: under the 1 ms bar or slower; node fetch bytes are not the limit |
| Traversal: drop the float t stack in closest_hit; BVH_STACK / BVH_MAX_DEPTH 32 -> 26 | as above | 29.44 | 23.59 | Kept: RMSE 0; scene 1 BVH = brute force. Fresh split before: bounce shadow ~12.6 ms, bounce closest_hit ~14.9 ms. Rejected: t-first triangle test, shared stack (+3.2), packed 16-bit stack (+1.6), stack 20, no bound checks, nearer leaf first (+2.2) |
| Depth prepass: world depth with an empty fragment shader, then lit shading with depth EQUAL (half bounce pass and full pass); lit.fs compiled once per pass (LIT_MODE define) | as above | 23.22, 23.50, 24.09 | 13.32, 13.64, 13.29 | Kept: RMSE 0, -10.2 ms. The tracing shader ran once per overlapping fragment in draw order; now once per pixel. Rejected: one global stack (+2.1), one walk call site for bounce and shadow ray (+0.9), split bounce into a closest_hit MRT pass and a shadow pass (no gain once overdraw is removed) |
| N split into off / distance / a-trous; the distance path is untouched and the a-trous normal plane is a second attachment written only by LIT_HALF_AUX | half res, 16 rays, spawn | starting build 13.34 (13.22, 13.46, 13.35) | distance 13.31 (13.26, 13.31, 13.35) | Kept: RMSE 0 vs starting build at 16 rays (13.34 vs 13.31) and at 2 rays (2.170 vs 2.167); cost unchanged within noise. Interleaved A/B, one session per ray count |
| Bounce filter off (new N mode) | half res, 16 rays, spawn | distance 13.32 (13.29, 13.34, 13.34) | off 13.24 (13.22, 13.26, 13.25) | Measurement only: saves ~0.1 ms; half-res grain is visible |
| A-trous spatial denoise: 5 passes, steps 1/2/4/8/16, 5x5 B3 spline, normal + depth + optional luminance edge stops (sigma_n 64, sigma_z 4, luma off) | half res, 16 rays, spawn | distance 13.32 (same session) | a-trous 13.58 (13.57, 13.61, 13.56) | Kept as default: +0.26 ms, keeps silhouettes and removes most grain. Interleaved 4-way session with off and the starting build |
| A-trous at the target look | half res, 2 rays, spawn | distance 2.17 (2.20, 2.15, 2.17) | a-trous 2.36 (2.38, 2.34, 2.37); off 2.16 (2.15, 2.16, 2.16) | Kept as default: +0.19 ms over distance and visibly cleaner than both, which smear (distance) or keep the 2-ray grain (off) |
| P path trace: sun NEE with the K stride plus a cosine continuation at every bounce, albedo throughput, sky on a miss, roulette after bounce 2; separate program sets keep P off untouched | half res, 16 rays, spawn, P on | P off 13.59 (13.65, 13.50, 13.61) | max 2 27.04 (27.65, 26.82, 26.65); max 3 31.50 (31.65, 31.45, 31.40); max 4 32.11 (31.67, 32.45, 32.20) | Kept as a mode, default off: P off RMSE 0 vs the starting build (13.63) and selects the unchanged one-bounce programs. Path on adds the bounce point's sky and deeper sun, so it is brighter and grainier at equal rays. Max 4 is +0.6 ms over max 3 because the roulette kills most low-throughput 4th bounces. One interleaved 8-build session |
| P path trace at the target look | half res, 2 rays, spawn, P on | P off 2.36 (2.36, 2.37, 2.35) | max 2 4.02 (4.03, 4.05, 3.99); max 3 4.43 (4.42, 4.44, 4.42); max 4 4.48 (4.45, 4.51, 4.47) | Same session: +1.66/+2.07/+2.12 ms over P off. At 2 rays the path result is visibly noisy even through a-trous |
| Baseline at the user's defaults (`16ec488` HTML), 6 runs of the same build | scene 4, BVH, 1 ray, full res, a-trous, IGN, K=1, P off, spawn | n/a | 2.77 (2.76, 2.76, 2.75, 2.77, 2.77, 2.79); frame avg 8.06-8.18 ms, worst 10.00 ms, ~123 FPS | Baseline for the work list. Renderer ANGLE Metal, Apple M5 Pro; RMSE 0 between runs |

Within one session runs vary by up to ~1.5 ms at 16 rays; sessions drift by ~5 ms, so compare only A/B pairs from the same session.

### Passes
1. Done: noise floor measured.
2. Done, reverted: bounce-hit shadow ray length cap. Its K stride is kept as a quality knob.
3. Moved to work list item 7 (bounce ray length cap).
4. Done, kept: BVH build (all-axis SAH, 32 bins, leaf 2).
5. Tried, no gain: half-float and packed node layouts, depth-first node order.
6. Tried, no gain: triangle test variants. Kept instead: smaller traversal stack and the depth prepass.

## Work list
Order: techniques native to the flat-colour low-poly look first, then techniques from the Wolfenstein hybrid renderer, then the rest.

Each technique is added as a new toggle (a key or a new mode on an existing key); the defaults stay as they are. With the toggle off, the image must be unchanged (RMSE 0 against the baseline build) and the cost within noise. Record the toggle's GPU ms in the ledger against the 2.77 ms baseline. The user decides whether any toggle becomes a default.

Reference: Reinder Nijhoff, "Wolfenstein: Ray Tracing On using WebGL1" (2019), https://reindernijhoff.net/2019/03/wolfenstein-raytracing-on-using-webgl1/. Same hybrid split as this project (raster primary visibility, traced shadows and diffuse GI, GI in its own scaled render target). Source of items 3, 4, 5, 7 and 8.

1. Per-vertex GI: trace bounce rays from each mesh vertex into a vertex texture, interpolate across the face. The PS2 era lit per vertex; noise-free, no screen-space filter. Unknown: cost at up to 360k vertices vs per-pixel rays.
2. Face-ID-aware filter: edge-stop on face identity, so the filter blurs freely within a flat face and never across one. Face = one flat, single-colour polygon as `generate.c` emits it (a wall quad is one face, not two triangles), so the filter does not seam along a quad's diagonal. GLSL ES 3.00 has no `gl_PrimitiveID`; the ID must come from the vertex data.
3. Light grid for many lights: a texture of the nearest few lights per town grid cell; street lamps and windows as lights, each sampled with a shadow ray. Covers emissive surfaces.
4. Soft sun shadow: shadow ray aimed at a random point on the sun disk.
5. Full-frame TAA: Halton camera jitter, reprojection, 3x3 neighbourhood clamp. Anti-aliases edges and averages 1-sample shadows and lights.
6. Alternatives to 1, if it does not hold up: per-face irradiance cache; probe grid (DDGI style) on the town grid.
7. Bounce ray length cap: a `[chosen]` tunable; misses beyond it return sky; fog hides far hits. Wolfenstein caps at 20 units.
8. Reflections: one ray per pixel through the bounce code, blended by a material factor.
9. Importance sampling, spatial then temporal ReSTIR: once there are many lights.
10. Moving objects: per-object BVH plus a per-frame top-level BVH; needs per-pixel motion vectors for SVGF and TAA.

Done: edge-aware filtering (a-trous) and A-SVGF, both on N.

## Known issues
- The collision list is full at scenes 3-4 (512 of 512). Some solid props have no collider.

## Glossary
- **Ray tracing in a shader**: each pixel's shader computes where a line from a point in a direction hits the scene, by maths on the scene data.
- **Bounce light / indirect light**: light that reaches a surface after reflecting off another surface.
- **Cosine-weighted rays**: more rays near the surface normal, where light contributes most.
- **BVH (bounding volume hierarchy)**: a tree of boxes around groups of triangles. A ray skips every group whose box it misses.
- **SAH (surface area heuristic)**: build rule that splits where the expected ray cost, by box surface area times triangle count, is lowest.
- **Blue noise**: random values with no low-frequency clumps; grain looks even and fine instead of blotchy.
- **Importance sampling**: aiming rays where light is likely to come from.
- **ReSTIR**: pixels share their best light samples with neighbours, and in the temporal form with the previous frame.
- **Face**: one flat, single-colour polygon of the generated mesh; may span several triangles.
- **A-SVGF**: spatiotemporal denoiser that blends in history per pixel and drops it where lighting changes.
- **Edge-aware blur**: averaging a pixel with its neighbours only where they lie on the same surface.
