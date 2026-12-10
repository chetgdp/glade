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
    .depth = 11.0f,                              // [chosen] past the fire (6.5) and the letters (4): the prisoners' flat floor
    .ceil_front = 4.2f,                          // [chosen] above the top of the view (~2.6 m on the wall); the chamber's rock goes on above
    .wall_bottom = -0.3f,                        // [chosen] the front wall's relief reaches under the floor
    .rock_scale = 2.6f,                          // [chosen] blocks ~0.7 m, layers ~0.45 m (the old cave's)
    .rock_relief = 0.16f,                        // [chosen] the old cave's 16 cm: faces read under the raking light
    .strata = 0.35f,                             // [chosen] sedimentary bands, as in a limestone cave
    .cavity = 0.35f,                             // [chosen]
    .rock_lo = { 0.16f, 0.125f, 0.10f },         // [chosen] shadowed rock (the old cave's)
    .rock_hi = { 0.62f, 0.51f, 0.40f },          // [chosen] pale limestone (the old cave's)
    .floor_albedo = { 0.20f, 0.16f, 0.13f },     // [chosen] packed earth (the old cave's)
    .floor_relief = 0.03f,                       // [chosen]
    .floor_detail = 0.5f,                        // [chosen] earth is smoother than rock
    .wet_refl = 0.15f,                           // [chosen] a seep's sheen; the mirror keeps most of the rock's own light
    .floor_refl = 0.05f,                         // [chosen] trodden earth, barely
    .stone_albedo = { 0.10f, 0.09f, 0.08f },     // [chosen] soot-blackened
    .stones = 9,                                 // [chosen]
    .stone_ring = 0.32f,                         // [chosen] a ~0.6 m pit (the 10 Hz puffing below is a ~0.2 m pool fire's)
    .ash_albedo = { 0.05f, 0.045f, 0.04f },      // [chosen]
    .heads = 2,                                  // [chosen] the old cave's two
    .head_at = { { -0.50f, 0.64f, 1.75f }, { 0.55f, 0.62f, 1.80f } },   // [chosen] only the tops show at the bottom edge (16:10 frame)
    .head_r = { { 0.095f, 0.12f, 0.11f }, { 0.09f, 0.115f, 0.105f } },  // [chosen]
    .head_albedo = { 0.025f, 0.02f, 0.018f },    // [chosen] dark hair
    .pit_half = 0.45f,                           // [derived] stone ring 0.32 + a stone's half width 0.11, rounded up: the heat keeps you off
    .pit_height = 12.0f,                         // [derived] up into the rock above (the chamber is 5.5-8 m here): a jump, an air jump and a mantle cannot top the flames
    .prisoner_half = { 0.25f, 0.20f },           // [derived] the shoulders' half width 0.21 and half depth 0.11, plus the body behind them
    .prisoner_height = 12.0f,                    // [derived] the same: nobody stands on a prisoner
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


// ---- the movement system, copied from raylib_3D_test (prairie) with its provenance tags ----
// Hero-dependent stats are Seven (hero_gigawatt), dash bucket 2. Not blended with other heroes.
static const MoveParams DEFAULT_MOVE_PARAMS = {
    .tick_dt = TICK_DT,
    .move_speed = 6.7f, .sprint_speed = 1.8f, .crouch_speed = 4.8f,
    .sv_friction = 4.0f, .sv_stopspeed = 100.0f * HU, .sv_accelerate = 10.0f, .sv_airaccelerate = 10.0f,
    .air_speed_cap = 30.0f * HU, .air_drag = 0.2f,
    .jump_speed = 295.0f * HU, .jump_height = 60.0f * HU, .gravity = 0.0f,   // derived in InitGame from jump_speed and jump_height
    .stamina_max = 3.0f, .stamina_cooldown = 4.5f,
    .ground_dash_time = 0.68f, .air_dash_time = 0.47f,
    .ground_dash_speed = 10.0f / 0.68f, .air_dash_speed = 8.0f / 0.47f, .air_dash_cap = 700.0f * HU,
    .dash_jump_open = 0.30f, .dash_jump_close = 0.55f,
    .dash_jump_hspeed = 813.0f * HU, .dash_jump_vspeed = 425.0f * HU,
    .dash_jump_air_control = 1.3f, .dash_jump_air_control_time = 0.25f,
    .slide_min_speed = 350.0f * HU, .slide_friction = 0.1875f,
    .slide_late_friction_dash = 3.1875f, .slide_late_friction_dashjump = 0.6875f,
    .slide_delay_dash = 1.0f, .slide_delay_land = 0.75f, .slide_delay_mantle = 0.75f, .slide_delay_walk = 0.6f,
    .stand_eye_h = 1.7f, .crouch_eye_h = 1.1f, .eye_h_rate = 6.0f,
    .down_dash_ticks = 28, .down_dash_cost = 0.5f, .down_dash_speed = 8.0f / 0.47f,
    .wall_reach = 0.3f, .wall_jump_cost = 0.5f, .wall_fatigue_time = 1.25f, .wall_fatigue_min = 0.5f,
    .wall_launch_speed = 295.0f * HU,
    .mantle_max_h = 160.0f * HU, .mantle_reach = 0.6f, .mantle_glide_speed = 550.0f * HU,
};

static const SourceMouse DEFAULT_MOUSE = {
    .m_filter = 0.0f,            // [Source1] off
    .customaccel = 0,            // [Source1] off
    .sensitivity = 1.0f,         // [doc] 1.0 with m_yaw 0.022 at 1600 DPI is the owner's 26 cm/360
    .m_yaw = 0.022f,             // [Source1] deg per count
    .m_pitch = 0.022f,           // [Source1]
    .cl_pitchdown = 89.0f,       // [Source1]
    .cl_pitchup = 89.0f,         // [Source1]
};

// The chains. A press of A then D then A... counts; the same key twice does not.
static const EscapeParams DEFAULT_ESCAPE = {
    .presses_needed = 20.0f,     // [chosen] ~3 s of steady alternating (6-7 a second); ADADAD is the first six
    .decay_delay = 0.45f,        // [chosen] a held rhythm (a press every ~0.15 s) never drains; a pause does
    .decay_rate = 0.30f,         // [chosen] a full bar empties in ~3 s of doing nothing
    .shake_min = 0.0015f,        // [chosen] m: a faint tremor as soon as you pull
    .shake_max = 0.010f,         // [chosen] m: ~1 cm at the edge of breaking; the text is still readable
    .shake_hz = 23.0f,           // [chosen] a rattle, above the 10 Hz of the fire's puffing
    .kick_m = 0.020f,            // [chosen] m: each counted press jerks the head 2 cm toward its side at full progress
    .kick_min_frac = 0.35f,      // [chosen] the first pulls are weak
    .kick_yaw_deg = 0.9f,        // [chosen] the same jerk as a turn of the head
    .kick_decay = 16.0f,         // [chosen] 1/s: back in ~0.1 s, before the next press
    .roll_deg = 1.2f,            // [chosen] the strain tilts the horizon at full progress
    .break_kick_m = 0.07f,       // [chosen] the lurch when the chains give
    .break_shake_time = 0.6f,    // [chosen] s
    .stand_rate = 1.4f,          // [chosen] m/s: 1.0 to 1.7 m in half a second
    .fov_blend_time = 0.7f,      // [chosen] s: the view opens from 50 deg to Source's 90 at 4:3 as he stands
};

// ---- the Grotte Chauvet ----
// Sources: Don Hitchcock, donsmaps.com/chauvetcave.html, its redrawn plan (images28/chauvetmapr.gif,
// after Philippe & Fosse 2003 and Clottes 2003, topography Le Guillou & Maksud) and the plan's notes;
// Sadier et al. 2012 / Genty et al. PNAS 2012 for the paleo-entrance. Map positions are where each
// chamber's label points on that plan, read off the 10 m bar [doc traced]. Heights relative to the
// Bear Hollows floor. [doc] = a figure the source gives; [chosen] = no figure given, estimated.
static const Chamber DEFAULT_CHAMBERS[CHAMBERS] = {
    // name               map (m E, m S)     floor   h_edge h_mid  radius
    { "Entrance Chamber",   { 69.7f, 201.7f },  3.0f,  2.4f,  4.0f, 10.0f },  // [chosen] heights: "floor covered with scree", sealed by rockfall [doc]; rising to it
    { "Brunel Chamber",     { 97.6f, 183.6f },  1.0f,  3.0f,  8.0f, 16.0f },  // [chosen] "vast and chaotic", "huge" [doc], no height given
    { "Morel Chamber",      { 89.5f, 219.6f },  1.5f,  2.4f,  3.0f,  8.0f },  // [chosen] reached by "an uncomfortable crawl" [doc]; floored at the body's headroom
    { "Recess of the Bears",{ 108.8f, 204.5f }, 1.0f,  2.4f,  3.5f,  6.0f },  // [chosen]
    { "Bear Hollows",       { 76.7f, 151.1f },  0.0f,  5.5f,  8.0f, 22.0f },  // floor: "50 metre wide", "perfectly flat floor" [doc]; datum and heights [chosen], h_edge above the letters panel (4.6 m)
    { "Red Panels Gallery", { 76.7f, 122.0f },  0.5f,  5.0f,  8.0f, 12.0f },  // [chosen] "high ceiling at its entrance, but the height decreases towards the back" [doc, no figure]
    { "Cactus Gallery",     { 97.6f, 126.7f },  1.0f,  3.0f,  5.0f, 10.0f },  // [chosen] collapse blocks [doc]
    { "Rouzaud Chamber",    { 97.6f,  97.6f },  2.5f,  2.4f,  2.4f,  8.0f },  // [chosen] "floor rises rapidly ... cannot stand upright" [doc]; held at min_headroom
    { "Candle Gallery",     { 72.0f,  98.8f }, -1.0f,  2.6f,  6.0f, 10.0f },  // floor 1.5 m below the Red Panels Gallery [doc]; "high in places, low in places" [doc] -> heights [chosen]
    { "Hillaire Chamber",   { 66.2f,  80.2f }, -1.0f,  4.0f, 17.0f, 15.0f },  // "about 30 metres in diameter" (radius) and "ceiling up to 17 metres" [doc]; floor and h_edge [chosen], "entrance ... is low" [doc]
    { "Skull Chamber",      { 53.5f,  59.3f }, -2.0f,  3.0f,  9.0f, 12.0f },  // [chosen] ceiling "lower than the Hillaire Chamber", floor "resembles an amphitheatre" [doc]
    { "Crosshatching",      { 38.3f,  34.9f }, -1.5f,  2.4f,  4.0f, 14.0f },  // [chosen] "low ceiling except in the central portion" [doc]
    { "Megaloceros Gallery",{ 76.7f,  52.3f },  0.0f,  2.4f,  3.0f,  9.0f },  // [chosen] "the low ceiling ... allows only a single path" [doc]
    { "End Chamber",        { 89.5f,  26.7f }, -4.0f,  5.0f, 12.0f, 14.0f },  // floor 4 m below the Megaloceros Gallery, "ceilings from five metres to 12 metres" [doc]
    { "Sacristy",           { 76.7f,  12.8f }, -4.0f,  2.4f,  4.0f,  8.0f },  // [chosen] reached by a small corridor off the End Chamber, "the floor continues level" [doc]
    { "Belvedere",          { 98.8f,  16.3f }, -2.0f,  2.4f,  3.0f,  6.0f },  // floor "two metres above the floor of the End Chamber" [doc]; heights [chosen]
};

static const ShellSpec DEFAULT_SHELL = {
    .vault = 8.0f,               // [chosen] walls lean into the vault over 8 m: a 30 m chamber reaches h_mid in its middle
    .min_headroom = 2.4f,        // [chosen] the walking capsule is 2.1 m (eye 1.7 + head sphere 0.4): crawls are raised to this
    .floor_jitter = 0.12f,       // [chosen] facets on the floor; the trodden clay is near flat [doc: "perfectly flat" in the Bear Hollows]
    .ceil_jitter = 0.6f,         // [chosen] the ceiling's "pockets and pendants" [doc] as faceting
    .room_blend = 4.0f,          // [chosen]
    .collapse_map = { 60.4f, 69.8f },   // the grey patch on the plan [doc traced]
    .collapse_r = 5.0f,          // "about ten metres in diameter" [doc]
    .collapse_depth = 4.0f,      // "four metres deep" [doc]
    .shaft_height = 10.0f,       // "a ten metre shaft through a hole in the roof of the huge Brunel Chamber" [doc]
    .shaft_r = 0.9f,             // [chosen] the widened "rabbit hole"; the plan's hexagon (build_plan.py)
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

// The handheld torch (F), lit once the chains are broken. Held in the right hand, ahead of and below
// the eye. The falloff is I / (d + soften)^2 inside a window that fades it out between range_in and
// range_out, so it reaches ~15 m without the rock a metre away going white. At the default exposure
// (0.45) a mid limestone (albedo ~0.35) facing it comes out about 0.62 display at 1.5 m, 0.46 at
// 3 m, 0.20 at 8 m, 0.12 at 12 m (display = ACES(radiance x exposure)^(1/2.2)); the fire's own wall,
// at 6.5 m, is about 0.5.
static const TorchSpec DEFAULT_TORCH = {
    .offset = { 0.30f, -0.35f, 0.45f },   // [chosen] right hand: 30 cm right, 35 cm below, 45 cm ahead of the eye
    .radius = 0.35f,             // [chosen] the body stops this far from the flame, so it never sits inside the rock's near field
    .intensity = 30.0f,          // [chosen]
    .soften = 3.0f,              // [chosen] m
    .range_in = 11.0f,           // [chosen] m
    .range_out = 17.0f,          // [chosen] m
    .flicker_depth = 0.55f,      // [chosen] the fire's
    .col_low  = { 1.00f, 0.20f, 0.030f },   // [doc] ~1700 K blackbody in linear sRGB, as the fire
    .col_high = { 1.00f, 0.36f, 0.085f },   // [doc] ~2100 K blackbody in linear sRGB, as the fire
    .rate = 1.0f,                // [chosen] the fire's octaves
};

// ---- the way out ----
// The modern entrance: "a ten metre shaft through a hole in the roof of the huge Brunel Chamber"
// [doc, donsmaps]; the sketch has it climbed in stages to a "widened rabbit hole" that runs out to
// the cliff. Here: the ladder rises through the roof hole of the plan's shaft (chauvet_plan.h) into
// a square tube, a 6 m passage runs along -x, and it opens onto a flat plain of open sky.
// The plain lies above the highest rock of the cave, so nothing of the cave shows from it.
static const ExitSpec DEFAULT_EXIT = {
    .shaft_half = 0.8f,          // [chosen] 1.6 m inside: wider than the body (0.8 m), the plan's hole is 0.9 m round
    .wall = 0.4f,                // [chosen]
    .passage_len = 4.0f,         // [chosen] short: "a short passage at the top leading out"
    .hut_h = 2.6f,               // [chosen] over the 2.1 m standing capsule
    .roof = 0.4f,                // [chosen]
    .plateau_over = 0.8f,        // [chosen] the plain sits over the dome of the Hillaire Chamber
    .plateau_thick = 1.0f,       // [chosen]
    .plain = 1400.0f,            // [chosen] under the 1500 m far plane: the plain runs out to the haze
    .walk_out = 22.0f, .walk_side = 18.0f, .walk_back = 6.0f,   // [chosen] the invisible walls: he cannot walk off the world
    .wall_h = 24.0f,             // [derived] a jump, an air jump and a mantle (1.1 + 1.1 + 1.6 m) cannot top it
    .rail_x = 0.55f,             // [chosen] the rails stand on the tube's far (+x) side
    .rail_half = 0.28f,          // [chosen] rails 0.56 m apart
    .rail_w = 0.06f,             // [chosen]
    .rung_gap = 0.75f,           // [chosen] extreme low poly: one box a rung
    .plain_albedo = { 0.20f, 0.17f, 0.11f },    // [chosen] dry earth
    .hut_albedo = { 0.45f, 0.38f, 0.30f },      // [chosen] limestone, as the cave's pale rock
    .ladder_albedo = { 0.40f, 0.40f, 0.42f },   // [chosen] alloy (the sketch's catwalk and ladder)
};

// Source's ladders, simplified: in the volume in front of the rails and looking at them, W climbs
// and S goes down, gravity is off, Space lets go.
static const LadderParams DEFAULT_LADDER = {
    .climb_speed = 200.0f * HU,  // [doc] Source SDK gamemovement.cpp MAX_CLIMB_SPEED 200 u/s (Deadlock's own is not public)
    .reach = 0.9f,               // [chosen] m in front of the stand point
    .grab_width = 0.5f,          // [chosen] m either side of the rails' middle
    .face_dot = 0.5f,            // [chosen] looking within 60 degrees of the rails
    .snap_rate = 12.0f,          // [chosen]
    .top_margin = 0.6f,          // [chosen] the last climbing height under the top
    .topout_time = 0.45f,        // [chosen] over the pit onto the passage floor, like the mantle's
    .mount_time = 0.40f,         // [chosen]
    .hop = 0.45f,                // [chosen]
    .off_speed = 2.5f,           // [chosen]
    .off_up = 1.5f,              // [chosen]
};

// The sun, once out: one directional light with a traced shadow, plus a sky fill. It lights only the
// open air and the passage (lit.fs dayLight), so inside the cave the fire is still the only light.
// Linear radiance in the fire's units: a sunlit pale surface comes out ~0.7 display at the day's
// exposure, shade ~0.35. The eye adapts: the ACES input scale eases to exposure_scale in the
// passage and over the plain, and back in the cave (about 1.5 s).
static const DaySpec DEFAULT_DAY = {
    .elevation = 30.0f,          // [chosen] deg: the sun reaches ~4.5 m along the floor under the 2.6 m roof, to the pit
    .azimuth = 20.0f,            // [chosen] deg off the passage's axis, so the lit patch is slanted
    .sun = { 6.0f, 5.6f, 4.9f }, // [chosen] warm white (~5500 K)
    .sky = { 1.0f, 1.3f, 1.7f }, // [chosen] blue fill, about a sixth of the sun
    .exposure_scale = 0.5f,      // [chosen] with the cave's 0.45: 0.225
    .adapt_rate = 1.5f,          // [chosen] 1/s
    .sky_from = 7.0f, .sky_to = 2.0f,   // [chosen] the background turns to the day sky as he climbs the last 5 m
    .horizon = { 0.74f, 0.82f, 0.90f }, // [chosen] display space
    .zenith = { 0.28f, 0.50f, 0.85f },  // [chosen]
};

static const View DEFAULT_VIEW = {
    .eye = { 0.0f, 1.0f, 2.6f },                 // [chosen] seated low, 2.6 m from the wall
    .target = { 0.0f, 1.30f, 0.0f },             // [chosen] a slight low angle: looks up ~6 deg, little keystone on the text
    .fovy = 50.0f,                               // [chosen]
    .default_fov = 90.0f,                        // [doc] Source's fov default, horizontal at 4:3 (prairie); used once free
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
