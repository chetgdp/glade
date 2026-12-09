// default.h
// every tunable, with a provenance tag on each entry.
//   [doc]     a documented number, source named
//   [derived] computed from other values
//   [chosen]  no source; picked by eye for this scene
#ifndef DEFAULT_H
#define DEFAULT_H

#include "scene.h"

// The article is a data file: cave_test/article.txt, compiled in with #embed (see init.c).
// Swap the file to put other words on the wall.

#define TICK_DT (1.0f / 64.0f)                   // [chosen] same 64 Hz sim tick as raylib_3D_test

// Cave sizes for the 1-4 keys. The generator spends the budget on the rock grids (the fire pit, the
// two heads and the letters are fixed), so each preset is one fixed triangle count, as in
// raytrace_ps2_test. Preset 1 stays under BRUTE_FORCE_MAX_TRIS so T can compare brute force.
static const CaveSpec DEFAULT_SCENE_PRESETS[SCENE_PRESETS] = {
    { .triangle_budget = 1000 },     // [chosen] brute-force scale: the wall is a few dozen facets
    { .triangle_budget = 15000 },    // [chosen]
    { .triangle_budget = 60000 },    // [chosen]
    { .triangle_budget = 120000 },   // [chosen] the PS2-scale target, raytrace_ps2_test's scene 4
};
#define DEFAULT_SCENE_PRESET 3       // [chosen] scene 4: ~5 cm facets on the wall, so the relief bends the letters

static const Room DEFAULT_ROOM = {
    .x0 = -4.5f, .x1 = 4.5f,                     // [chosen] wider than the view and its sway: the side walls only show in the bounce
    .depth = 11.0f,                              // [chosen] past the fire (6.5) and the letters (4), then the passage
    .ceil_front = 4.2f, .ceil_back = 5.0f,       // [chosen] above the top of the view (~2.6 m on the wall)
    .wall_bottom = -0.3f,                        // [chosen] the front wall's relief reaches under the floor
    .rock_scale = 2.6f,                          // [chosen] blocks ~0.7 m, layers ~0.45 m (the old cave's)
    .rock_relief = 0.16f,                        // [chosen] the old cave's 16 cm: faces read under the raking light
    .side_relief = 0.25f,                        // [chosen] rougher where nothing has to be read
    .strata = 0.35f,                             // [chosen] sedimentary bands, as in a limestone cave
    .cavity = 0.35f,                             // [chosen]
    .rock_lo = { 0.16f, 0.125f, 0.10f },         // [chosen] shadowed rock (the old cave's)
    .rock_hi = { 0.62f, 0.51f, 0.40f },          // [chosen] pale limestone (the old cave's)
    .floor_albedo = { 0.20f, 0.16f, 0.13f },     // [chosen] packed earth (the old cave's)
    .floor_relief = 0.03f,                       // [chosen]
    .floor_detail = 0.5f,                        // [chosen] earth is smoother than rock
    .wet_refl = 0.15f,                           // [chosen] a seep's sheen; the mirror keeps most of the rock's own light
    .floor_refl = 0.05f,                         // [chosen] trodden earth, barely
    .wall_share = 0.55f, .floor_share = 0.18f, .ceil_share = 0.12f,   // [chosen] the wall is what is read; the rest only bounces
    .stone_albedo = { 0.10f, 0.09f, 0.08f },     // [chosen] soot-blackened
    .stones = 9,                                 // [chosen]
    .stone_ring = 0.32f,                         // [chosen] a ~0.6 m pit (the 10 Hz puffing below is a ~0.2 m pool fire's)
    .ash_albedo = { 0.05f, 0.045f, 0.04f },      // [chosen]
    .heads = 2,                                  // [chosen] the old cave's two
    .head_at = { { -0.50f, 0.64f, 1.75f }, { 0.55f, 0.62f, 1.80f } },   // [chosen] only the tops show at the bottom edge (16:10 frame)
    .head_r = { { 0.095f, 0.12f, 0.11f }, { 0.09f, 0.115f, 0.105f } },  // [chosen]
    .head_albedo = { 0.025f, 0.02f, 0.018f },    // [chosen] dark hair
};

// Legibility sets most of these. Body em on the wall is up to 0.085 m; at 50 deg vertical fov from 2.6 m
// that is ~28 px per em at 1280x800. The penumbra on the wall is 2 * fire.radius * occ_z / (fire.z - occ_z),
// kept under a stroke width (~0.1 em).
static const Page DEFAULT_PAGE = {
    .occ_z = 4.0f,                               // [chosen] between the prisoner (z 2.6) and the fire (z 6.5); scale 6.5 / 2.5 = 2.6 [derived]
    .em_max = 0.085f,                            // [chosen] ET Book's x-height is small
    .min_col_em = 17.0f,                         // [chosen] ~34 characters a line on a phone
    .line_h = 1.45f,                             // [chosen]
    .para_gap = 0.55f,                           // [chosen]
    .title_em = 1.9f, .subtitle_em = 0.85f,      // [chosen]
    .max_col_em = 30.0f,                         // [chosen] ~60 characters a line, a comfortable measure
    .col_fill = 0.84f,                           // [chosen] narrow screens get a narrower column first, then smaller text
    .pad_em = 1.0f,                              // [chosen]
    .win_margin = 0.3f,                          // [chosen] covers the tilt of the wall to the view and the relief
    .lead_frac = 0.30f,                          // [chosen] the title starts in the upper third
    .end_frac = 0.55f,                           // [chosen] the last line comes to rest near the middle
    .letter_depth_em = 0.12f,                    // [chosen] a cut-out about as thick as a stroke; thin, so a slanted ray sees no side wall
    .flatten_tol_em = 0.006f,                    // [derived] 0.006 em is ~0.5 mm on the wall at the widest em: under a tenth of a pixel
    .letter_albedo = { 0.20f, 0.14f, 0.09f },    // [chosen] dark wood, seen only by the bounce and the mirror
};

static const Scroll DEFAULT_SCROLL = {
    .follow = 12.0f,                             // [chosen] glide time ~0.1 s
    .fling = 0.35f,                              // [chosen]
    .wheel_gain = 1.0f,                          // [chosen] wheel px map 1:1 onto wall px
    .key_lines = 2.0f,                           // [chosen]
    .page_frac = 0.75f,                          // [chosen] a page keeps a quarter screen of context
};

static const Fire DEFAULT_FIRE = {
    .base = { -2.2f, 0.0f, 6.5f },               // [chosen] behind and to the left: raking light across the rock
    .light_y = 0.40f,                            // [chosen] below the letters, so the shadow rises up the wall
    .radius = 0.0015f,                           // [derived] the old cave's 1.2-1.8 mm flame: a ~5 mm penumbra on the wall, under a stroke
    .intensity = 42.0f * PI,                     // [derived] the old cave's 42 at exposure 1, now divided by PI d^2 (Lambert)
    .flicker_depth = 0.55f,                      // [chosen]
    .col_low  = { 1.00f, 0.20f, 0.030f },        // [doc] ~1700 K blackbody in linear sRGB (firelight 1700-1900 K)
    .col_high = { 1.00f, 0.36f, 0.085f },        // [doc] ~2100 K blackbody in linear sRGB
    .sway = { 0.004f, 0.004f },                  // [chosen] the text waves ~0.6 cm on the wall: alive, still readable
    .rate = 1.0f,                                // [chosen] noise octaves are 0.9, 2.6 and 10 Hz;
                                                 //   10 Hz is the puffing of a ~0.2 m pool fire, f = 1.5 / sqrt(D) (Cetegen & Ahmed 1993)
    .core_frac = 0.6f,                           // [chosen] L: the core keeps the crisp shadow, the tongues add faint ghosts
    .tongue_spread = 0.012f,                     // [chosen] a ghost lands (scale - 1) x 1.2 cm = ~2 cm off the core's shadow: a fringe, not a second line
    .tongue_rise = 0.025f,                       // [chosen]
};

static const View DEFAULT_VIEW = {
    .eye = { 0.0f, 1.0f, 2.6f },                 // [chosen] seated low, 2.6 m from the wall
    .target = { 0.0f, 1.30f, 0.0f },             // [chosen] a slight low angle: looks up ~6 deg, little keystone on the text
    .fovy = 50.0f,                               // [chosen]
    .sway = { 0.10f, 0.04f },                    // [chosen] chained: the head barely moves
    .follow = 2.0f,                              // [chosen]
};

static const Lighting DEFAULT_LIGHTING = {
    .hud = 1,
    .sky_gain = 1.0f,           // [chosen] the passage's radiance as it is: ~0.012 linear, the old cave's cold fill
    .exposure = 0.45f,          // [derived] the text's middle comes out at the old cave's ~0.25 linear: fire 0.29 x ~1.3 for the bounce, through ACES
    .ray_step = 0,              // [chosen] 1 ray per pixel
    .bounce = 1,
    .bounce_div = 1,            // [chosen] full res: the bounce target matches the framebuffer
    .blur_mode = 2,             // [chosen] 0 off, 1 distance blur, 2 a-trous, 3 SVGF, 4 a-trous + face stop; the N key cycles it
    .blur_radius_px = 8,        // [chosen] hid the grain at 64 rays in raylib_3D_test (4 half-res texels)
    .atrous_passes = 5,         // [chosen] step sizes 1, 2, 4, 8, 16 half-res texels
    .atrous_sigma_n = 64.0f,    // [chosen] dots below ~0.9 reject; a crease keeps its edge
    .atrous_sigma_z = 4.0f,     // [chosen] a tap at the centre's depth ramp keeps most of its weight
    .atrous_sigma_l = 0.0f,     // [chosen] 0 = luminance weight off; the bounce is the noisy signal it would test
    .svgf_alpha_min = 0.12f,    // [chosen] history keeps ~88% of its weight per frame once it is warm
    .svgf_history_max = 32.0f,  // [chosen] cap on the sample count; past it the blend stays at alpha_min
    .svgf_reject_k = 3.0f,      // [chosen] clamp band: a sample outside 3 sigma of the history is a firefly
    .svgf_reset_k = 12.0f,      // [chosen] beyond 12 sigma the sample is a lighting change; drop the history
    .svgf_moment_alpha = 0.2f,  // [chosen] the variance estimate learns at a fixed rate, so one rejection cannot starve it
    .svgf_var_floor = 0.0001f,  // [chosen] keeps a flat, fully converged region from rejecting every frame
    .svgf_depth_tol = 0.02f,    // [chosen] 2% of view distance; a half-texel reprojection error is well inside
    .svgf_normal_tol = 0.9f,    // [chosen] ~25 degrees; catches a silhouette or a steeply angled neighbour
    .svgf_sigma_l = 4.0f,       // [chosen] a tap further than 4 accumulated sigma in luma stops contributing
    .noise_mode = 0,            // [chosen] 0 IGN, 1 legacy blue map, 2 shifted Hammersley; the G key cycles it
    .bounce_shadow_stride = 1,  // [chosen] 1 = every bounce hit traces its shadow ray (exact); K key cycles 1/2/4/8/16/32
    .path_trace = 0,            // [chosen] one-bounce estimate; the P key switches to the path trace
    .path_max_bounces = 3,      // [chosen] cosine continuations after the first bounce; 3 reads past a corner
    // The C key: bounce ray length cap. The chamber is 11 m deep, so the town's 40 m cap is no cap.
    .ray_cap = 0,               // [chosen] the uncapped bounce stays the default
    .bounce_ray_max = 4.0f,     // [chosen] m: about the wall-to-letters distance, so C shows what the far cave adds
    // Work list item 1: per-vertex GI. One sample per vertex per pass, so the noise falls as the
    // sweep advances; the budget caps what a single frame pays.
    .vgi = 0,                   // [chosen] per-pixel bounce stays the default; the V key switches to per-vertex
    .vgi_samples = 16,          // [chosen] 16 rays per vertex reads smooth at the target view; the whole sweep costs ~0.7 s of frames once
    .vgi_budget = 32768,        // [chosen] 8 rows a frame: one pass takes 7 frames at scene 4, and a frame grows by ~0.6 ms instead of a hitch
    // The L key: the fire as a cluster (DEFAULT_FIRE.core_frac and the tongue shape).
    .lights = 0,                // [chosen] one fire: the article's shadow stays single and crisp
    .light_cell = 4.0f,         // [chosen] the grid over the chamber is 3 x 6 cells; every cell's four nearest lights are the four tongues
    .light_gain = 1.0f,         // [chosen] keeps the recorded intensities readable through ACES at the target exposure
    // Work list items 5 and 12: full-frame TAA. The camera is jittered by a Halton sample each
    // frame, so every pixel becomes a multi-sample estimate, and the reprojected history averages
    // the 1-sample soft shadow and the bounce noise as well. The X key cycles off, mode 1 (the
    // item 5 resolve), mode 2 (variance clipping in YCoCg, exponential blend, Catmull-Rom history)
    // and mode 3 (4x MSAA frame, no jitter, only the shading accumulated).
    .taa_mode = 2,              // [chosen] the camera is still, so the history holds; 2 clips by variance, so scrolled text and the flicker do not ghost, and it averages O's one disc sample
    .taa_history_max = 64,      // [chosen] mode 1: 64 frames, then the 1/64 blend floor holds the image converged
    .taa_depth_tol = 0.02f,     // [chosen] 2% of view distance, the band SVGF's reprojection test already uses
    .taa_blend = 0.1f,          // [chosen] mode 2: new-frame weight, ~10-frame exponential history (the item's starting value; measured in the ledger)
    .taa_light_blend = 0.05f,   // [chosen] mode 3: deeper, because geometry edges stay on the current frame, so only the shading can lag
    .taa_var_gamma = 1.0f,      // [chosen] mode 2: one standard deviation either side of the 3x3 YCoCg mean (2.5 measured worse: the Catmull-Rom loop feeds noise back)
    .taa_edge_tol = 0.02f,      // [chosen] mode 2: a 2% view-distance step in the 3x3 switches the history fetch to one texel
    .taa_edge_ratio = 0.3f,     // [chosen] mode 3: second depth difference over the first marks a silhouette (a grazing plane measures ~0.02-0.2, a step ~1)
    // The O key: the fire as a disc of DEFAULT_FIRE.radius instead of a point.
    .soft_fire = 1,             // [chosen] on: the old cave's soft edge (a point fire leaves stair-stepped letters); needs X to average its one sample
    // The M key: one mirror ray on the wet seeps and the trodden floor (DEFAULT_ROOM.wet_refl, floor_refl).
    .reflections = 0,           // [chosen] off, as in raytrace_ps2_test
    // Work list item 9: importance sampling of the tongues, then ReSTIR's spatial and temporal
    // reuse. Mode 0 draws the item-3 grid's four shadow rays; the Y key cycles the modes while L is on.
    .light_sampling = 0,       // [chosen] the four nearest lights stay the default
    .light_ris_candidates = 4, // [chosen] four draws, about one shadow ray a pixel at the half-res chain; 2 is 1.0-1.5 ms cheaper in a same-session A/B and visibly grainier
    .light_ris_history = 20,   // [chosen] a temporal reservoir stops accumulating at 20 samples, so a stale history cannot pin the estimate
};

// Bounce rays per pixel the R key steps through: the counts step 4 of the spec measures.
static const int DEFAULT_BOUNCE_RAYS[] = { 1, 2, 4, 8, 16, 32, 64 };   // [chosen]
#define BOUNCE_RAY_STEPS ((int)(sizeof(DEFAULT_BOUNCE_RAYS) / sizeof(DEFAULT_BOUNCE_RAYS[0])))

#endif // DEFAULT_H
