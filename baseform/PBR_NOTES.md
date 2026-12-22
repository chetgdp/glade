# PBR materials: working notes

## Design
- `SurfaceMaterial` (scene.h; raylib already owns `Material`): albedo (linear rgb), roughness,
  metallic, clearcoat, grain {NONE, WOOD, BRUSHED, SPECKLE}, emit.
- Per flat face: `FaceMaterial` 4 bytes {roughness, metallic, clearcoat, grain} in `World.face_mat`.
- GPU: RGBA8 per-corner map `gpu.mat_map` on `MAT_MAP_UNIT` (replaces the R32F refl map), same
  addressing as the face map.
- Every screen program (LIT_MODE 0 and 2, vgi inline, RIS, reflection variants) is compiled with
  `LIT_MATERIAL` and drawn through `lit_face.vs` / `lit_vgi_mat.vs`, which fetch the material.
  Half-resolution bounce passes keep `lit.vs` and no material.
- lit.fs: GGX D, height-correlated Smith, Schlick F (F0 0.04 / albedo for metal), diffuse x
  (1 - metallic); clearcoat lobe (roughness 0.1, F0 0.04) attenuates the base. Environment uses
  Karis's analytic env BRDF over the bounce estimate; with M on, one GGX-jittered ray replaces it
  by (1 - roughness); no ray at roughness >= 0.8. Coated faces trace the coat lobe.
- Grain from world position in the face plane, +-15% albedo, +-0.1 roughness, faded by fwidth.
- Enemy: `DEFAULT_ENEMIES.body` drives the raster capsule colour and `u_bone_col` in trace.fs.

## Defining a material
default.h: `static const SurfaceMaterial MAT_X = { {r,g,b linear}, rough, metal, coat, GRAIN_*, emit };`
generate.c: `material_faces(&MAT_X); <shapes, colour from palette or material_color(&MAT_X)>;
material_faces(&MAT_MATTE);`

## Mapping of old factors
ground 0.22 -> MAT_WET_STONE (rough 0.7, coat 0.5), window 0.35 -> MAT_WINDOW (rough 0.05),
town metal 0.65 -> MAT_PAINTED_METAL / MAT_LAMP_HEAD (coat 1), agora metal -> MAT_BRONZE
(metallic 1, rough 0.45), water 0.75 -> MAT_WATER (rough 0.02), jade 0.12 -> MAT_JADE (rough 0.3).
Demo: benches MAT_OAK x2 and MAT_VARNISHED_WOOD x2, lamp posts and fountain top dish
MAT_BRUSHED_STEEL.

## Verification (2026-12-19)
- Build clean. Headless Metal recording ok, no console errors or pageerror, no leftover chrome.
- GPU ms (perf HUD, single reading each, noisy): town M off 3.58 new / 3.77 old; town M on
  3.84 / 3.96; agora M on 5.13 / 7.00. No measurable regression.

## Known gaps
- Traced hits (bounce, reflection) still shade Lambert with tri_albedo: no material on secondary hits.
- Enemy capsules raster with raylib's unlit default shader; the material only sets colour.
- Lamp grid lights have no specular lobe and still add without albedo (pre-existing), now x (1 - metallic).
- Without TAA, rough reflection jitter is visible as per-pixel noise.
- Water at grazing view reads paler than before (Fresnel reflects the sky).
