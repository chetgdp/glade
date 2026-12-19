// default.h
// all tunable parameters, with provenance tags on each entry.
// Hero-dependent stats are Seven (hero_gigawatt), dash bucket 2. Not blended with other heroes.
#ifndef DEFAULT_H
#define DEFAULT_H

#include "scene.h"

static const MoveParams DEFAULT_MOVE_PARAMS = {
    .tick_dt = 1.0f / 128.0f,   // [chosen] 128 Hz: half the input-to-tick latency of 64 Hz; every timer is in seconds
    .move_speed = 6.7f, .sprint_speed = 1.8f, .crouch_speed = 4.8f,
    .sv_friction = 4.0f, .sv_stopspeed = 100.0f * HU, .sv_accelerate = 10.0f, .sv_airaccelerate = 20.0f,
    .air_speed_cap = 40.0f * HU, .air_drag = 0.0f,
    .jump_speed = 295.0f * HU, .jump_height = 60.0f * HU, .gravity = 0.0f,   // gravity set in init_movement
    .stamina_max = 3.0f, .stamina_cooldown = 4.5f,
    .ground_dash_time = 0.68f, .air_dash_time = 0.47f,
    .ground_dash_speed = 10.0f / 0.68f, .air_dash_speed = 8.0f / 0.47f, .air_dash_cap = 700.0f * HU,
    .dash_jump_open = 0.30f, .dash_jump_close = 0.55f,
    .dash_jump_hspeed = 813.0f * HU, .dash_jump_vspeed = 425.0f * HU,
    .dash_jump_air_control = 1.3f, .dash_jump_air_control_time = 0.25f,
    .slide_speed = 300.0f * HU, .slide_jump_hspeed = 550.0f * HU, .slide_chain_gain = 50.0f * HU, .slide_chain_window = 0.234375f,
    .stand_eye_h = 1.7f, .crouch_eye_h = 1.1f, .eye_h_rate = 6.0f,
    .down_dash_window = 28.0f / 64.0f, .down_dash_cost = 0.5f, .down_dash_speed = 8.0f / 0.47f,
    .wall_reach = 0.3f, .wall_jump_cost = 0.5f, .wall_fatigue_time = 1.25f, .wall_fatigue_min = 0.8f,
    .wall_hold_beats = 1.0f, .wall_slip_speed = 2.0f, .wall_launch_speed = 295.0f * HU,
    .mantle_max_h = 160.0f * HU, .mantle_reach = 0.6f, .mantle_glide_speed = 550.0f * HU,
    .beat = 0.46875f, .knife_speed = 128.0f, .knife_cooldown_beats = 1.0f,
};

// The five scenes the 1-5 keys switch between: the small town on 1, the movement course on 2, the jade agora on 3,
// the vertical court on 4 and the island map on 5. The town generator walks the blocks in a fixed order and stops
// when the next object would pass the budget, so each preset is one fixed triangle count.
// Preset 1 stays under BRUTE_FORCE_MAX_TRIS so brute force can run against the BVH on the same scene.
static const SceneSpec DEFAULT_SCENE_PRESETS[SCENE_PRESETS] = {
    { .triangle_budget = 1000,   .seed = 1, .blocks_x = 1, .blocks_z = 1, .block_size = 18.0f, .street_width = 8.0f, .ground_cell = 16.0f },  // [chosen]
    // Movement course: a 200 m flat floor (block_size plus ground()'s 40 m margin each side), ramps, wall-jump walls and
    // mantle ledges. Seed only jitters the colours; the layout is fixed in generate.c.
    { .triangle_budget = 4000,   .seed = 1, .blocks_x = 1, .blocks_z = 1, .block_size = 120.0f, .street_width = 0.0f, .ground_cell = 10.0f, .layout = SCENE_MOVEMENT },  // [chosen]
    // Jade agora: a 580 m floor (500 m plus the 40 m margins) holding a 224 m stem street that ends in a T on a 320 m
    // cross street, the walled cong court, the open field and the terrace. Seed only jitters the colours.
    { .triangle_budget = 60000,  .seed = 1, .blocks_x = 1, .blocks_z = 1, .block_size = 500.0f, .street_width = 0.0f, .ground_cell = 16.0f, .layout = SCENE_AGORA },   // [chosen]
    // Vertical court: block_size is the 64 m footprint; ground() adds 8 m of apron past the perimeter wall. Every
    // colour is fixed in DEFAULT_VERTICAL, so the seed and the cell size are unused.
    { .triangle_budget = 4000,   .seed = 1, .blocks_x = 1, .blocks_z = 1, .block_size = 64.0f, .street_width = 0.0f, .ground_cell = 1.0f, .layout = SCENE_VERTICAL },  // [chosen]
    // Island map: one 512 x 512 m heightfield (DEFAULT_MAP), one sea plane, the waterfall's quads and about 1300 trees of
    // 11 triangles each. block_size is the map's width, so the light grid and the ground extents cover it.
    { .triangle_budget = 58000,  .seed = 5, .blocks_x = 1, .blocks_z = 1, .block_size = 512.0f, .street_width = 0.0f, .ground_cell = 4.0f, .layout = SCENE_MAP },  // [chosen]
};

// Scene 3 (the agora). [doc] values come from the measured monuments in the synthesis notes; [derived] from those
// and the movement numbers above; [chosen] where no source binds.
static const AgoraSpec DEFAULT_AGORA = {
    .street_w = 16.0f,              // [doc] Erlitou's roads are 10-20 m wide
    .stem_n = -112.0f,              // [chosen] the stem runs 224 m from the south gate, ~11 s of bunny hop at 20 m/s
    .stem_s = 112.0f,               // [chosen] symmetric about the spawn, so it is the midpoint of the stem
    .cross_half = 160.0f,           // [chosen] 320 m: the longer straight; it carries the bi gates near its ends
    .tier_h = 3.2f,                 // [derived] under mantle_max_h (160 u = 4.06 m) with the 0.6 m reach to spare
    .terrace_w = 96.0f,             // [doc] Mojiaoshan is 670 x 450 m, 1.49 : 1; 96 x 64 keeps 1.5 : 1
    .terrace_d = 64.0f,             // [doc] (as above)
    .tier_inset_x = 12.0f,          // [chosen]
    .tier_inset_z = 10.0f,          // [chosen]
    .ramp_s = 32.0f,                // [doc] M1001 ramps: S 30.7, N 19.5, E 14.2, W 11 m
    .ramp_n = 20.0f,                // [doc]
    .ramp_e = 14.0f,                // [doc]
    .ramp_w = 11.0f,                // [doc]
    .cong_w = 16.0f,                // [derived] makes the bore 0.29 x 16 = 4.6 m, scene 2's chained wall-jump chimney
    .cong_h_ratio = 0.5f,           // [doc] Cong King: 8.9 cm high on a 17.4 cm collar
    .cong_bore_ratio = 0.29f,       // [doc] Cong King bore 5.0 cm on 17.4 cm
    .slot_w = 1.6f,                 // [chosen] two body widths, a threadable gap
    .tall_w = 3.2f,                 // [chosen]
    .tall_ratio = 6.0f,             // [doc] BM tall cong 49 x 8 cm; V&A 43.2 x 7.5 cm
    .tall_sections = 17,            // [doc] BM 49 cm cong: 17 sections
    .tall_taper = 0.86f,            // [doc] tall cong narrow toward the bottom
    .bi_hole = 0.58f,               // [doc] early large-holed bi 5.3 / 9.2 cm (late bi run 1/4-1/6, too small to pass)
    .ring_in = 11.5f,               // [derived] clears the great cong's corner at 8 * sqrt(2) = 11.3 m
    .ring_out = 15.5f,              // [chosen]
    .ring_y = 4.0f,                 // [chosen] 3.5 m headroom under the ring for the 2.1 m capsule
    .court_half = 30.0f,            // [chosen]
    .wall_h = 3.2f,                 // [derived] a mantle, like the tiers
    .wall_t = 3.0f,                 // [doc] Erlitou palace wall ~2 m on top, over 3 m at the base
    .gate_mid = 6.4f,               // [doc] Erlitou 一门三道: 3.2 m centre, 2.6-2.9 m sides, scaled x2
    .gate_side = 5.4f,              // [doc]
    .gate_pier = 2.0f,              // [chosen]
    .stoa_h = 4.0f,                 // [derived] roof top a mantle from the ground; 3.4 m under the slab
    .stoa_w = 8.0f,                 // [chosen]
    .stoa_bay = 8.0f,               // [chosen]
    .dam_h = 2.0f,                  // [chosen]
    .dam_top = 8.0f,                // [chosen]
    .dam_side_deg = 30.0f,          // [derived] walkable (n.y 0.87 > 0.7): run straight over it
    .dam_end_deg = 10.0f,           // [chosen] a slide carries up onto it
    .rampart_h = 4.0f,              // [doc] Liangzhu city wall ~4 m high on a very wide base
    .rampart_top = 6.0f,            // [chosen]
    .rampart_deg = 20.0f,           // [chosen]
    .rampart_x = 206.0f,            // [chosen] the floor reaches 290 m, so the outer slopes stay on it
    .rampart_s = 154.0f,            // [chosen]
    .rampart_n = -262.0f,           // [chosen] the north side is hills (以山为郭)
    .plinth_pitch = 16.0f,          // [chosen] one ding every street width
    // Flat ground colours: each area one solid colour of its material, no grid or variation.
    .ground_dirt = { 150, 112, 72, 255 },      // [chosen] plain brown packed earth, the bhop field
    .ground_outside = { 124, 96, 66, 255 },    // [chosen] a darker brown beyond the rampart
    .ground_street = { 150, 150, 148, 255 },   // [chosen] plain grey stone
    .ground_forum = { 160, 160, 156, 255 },    // [chosen] a lighter grey stone for the paved piazza
    .ground_yard = { 172, 166, 150, 255 },     // [chosen] pale packed clay-stone floor of the courtyard
    .ground_court = { 176, 174, 162, 255 },    // [chosen] pale gravel of the cong court
    .ground_roof = { 168, 146, 112, 255 },     // [chosen] rammed-earth roof lanes, lighter than the ground dirt
    .ground_dam = { 140, 104, 68, 255 },       // [chosen] earth embankment, a touch darker than the field
    .ground_terrace = { 160, 128, 86, 255 },   // [chosen] rammed-earth tiers, lighter than the field
};

// Scene 4, the vertical court: a 64 x 64 m footprint stacked in four levels (ground, then three tiers of tier_h).
// Plan axes as the agora's: +x east, -z north, the spawn at the origin looking north. East half in this spec;
// the west half is the same plan turned 180 degrees about the spawn.
static const VerticalSpec DEFAULT_VERTICAL = {
    .half = 32.0f,              // [chosen] 64 m footprint
    .tier_h = 3.2f,             // [derived] the agora's tier: under mantle_max_h (4.06 m) with the 0.6 m reach to spare
    .street_half = 3.0f,        // [chosen] a 6 m street: narrow enough to jump across at the 3.2 m level
    .court_half = 12.0f,        // [chosen] a 24 m ricochet court: 9.6 m walls east and west, two pillars a body-and-a-half off each
    .shop_out = 14.0f,          // [chosen] the street-side 3.2 m terraces run from the street to x = 14
    .spine_in = 24.0f,          // [chosen] the east rooftop lane: 8 m wide, x 24 to 32, 9.6 m up
    .gap = 6.0f,                // [chosen] the rooftop breaks: a sprint jump clears them, a walk does not
    .ramp_deg = 20.0f,          // [chosen] walkable (cos 20 = 0.94 > 0.7), steep enough to read as a ramp
    .wall_t = 4.0f,             // [chosen] perimeter wall thickness
    .wall_h = 14.4f,            // [derived] 4.5 tiers: 4.8 m over the 9.6 m roofs, past the 4.06 m mantle reach
    .pillar_at = 8.5f,          // [chosen] pillar centres at (+-8.5, +-8.5): outside the 8 m enemy ring, 2.3 m from the walls
    .pillar_w = 2.4f,           // [chosen]
    .bridge_z = 26.0f,          // [chosen] the 6.4 m bridges cross the street at z = +-26
    .bridge_w = 4.0f,           // [chosen]
    .bridge_t = 0.8f,           // [chosen]
    // Flat colours, one per material; no variation.
    .ground_street = { 150, 150, 148, 255 },   // [chosen] grey stone, the agora's street colour
    .ground_court = { 176, 174, 162, 255 },    // [chosen] pale gravel, the agora's court colour
    .ground_earth = { 150, 112, 72, 255 },     // [chosen] brown packed earth: the apron past the wall
    .col_low = { 160, 128, 86, 255 },          // [chosen] tier 1 terraces and ramps: rammed earth
    .col_mid = { 128, 128, 126, 255 },         // [chosen] tier 2 halls: mid grey stone
    .col_high = { 176, 174, 168, 255 },        // [chosen] tier 3 tower and rooftop lanes: pale grey stone
    .col_pillar = { 118, 96, 66, 255 },        // [chosen] dark earth
    .col_wall = { 96, 96, 94, 255 },           // [chosen] dark grey stone perimeter
    .col_bridge = { 150, 150, 148, 255 },      // [chosen] grey stone
    // Lights: pillar tops over the court, under the bridges over the street, and at the roof-lane gap edges.
    .light_w = 0.6f,            // [chosen] a small block, a quarter of a pillar's width
    .light_h = 0.4f,            // [chosen]
    .light_clear = 0.1f,        // [chosen] just outside the block, so the light is not behind its own face
    .lane_inset = 0.8f,         // [chosen] on the roof, clear of the lane's edge
    .lane_from_gap = 0.6f,      // [chosen] right at the lip of the gap it marks
    .pillar_light = 24.0f,      // [derived] one lamp head's intensity: a pillar top 6.4 m up lights the court below
    .bridge_light = 12.0f,      // [derived] half a lamp head: the deck is 5.6 m over a 6 m street
    .lane_light = 8.0f,         // [derived] a third of a lamp head: it only has to mark the gap edge
    .light_warm = { 248, 230, 150, 255 },      // [chosen] the lamp heads' warm glow
    .light_lane = { 214, 176, 74, 255 },       // [chosen] the palette's ochre, so the roof edges read apart from the court
    // Night fade, driven by the sun elevation: 0.05 is 18:18 at dusk and 06:42 at dawn, -0.20 is
    // 19:16 and 05:44, so the fade takes about an hour of sky time (a minute of play) each way.
    .lamp_el_on = 0.05f,        // [chosen] just before sunset (18:30), when the sky starts to warm
    .lamp_el_full = -0.20f,     // [chosen] past the stars' own fade band (-0.12 to -0.35): full by deep dusk
};
// Scene 5, the island map. One heightfield of `cell`-metre facets over 2 * half metres each way, and
// one water plane at sea level. Every biome is a range of the same height function, so the coast,
// the river, the lake and the sea all meet the water at the same level and nothing is authored twice.
static const MapSpec DEFAULT_MAP = {
    .half = 256.0f,          // [chosen] 512 m: 128 x 128 cells = 32768 heightfield facets at 4 m
    .cell = 4.0f,            // [chosen] 4 m low-poly facets
    .sea_level = 0.0f,       // [chosen] matches floor plane y = 0 so water walks cleanly
    .sea_bed = -9.0f,        // [chosen] deep enough to read as open sea/ocean
    .rock_slope = 0.80f,     // [chosen] n.y below ~37 degrees is bare rock or sandstone strata
    .strait_x = -24.0f,      // [chosen] central strait/channel separating western green & eastern desert halves
    .strait_w = 26.0f,       // [chosen] strait width in the north; widens into the channel southward
    .massif_x = 30.0f, .massif_z = -210.0f, // [chosen] northern alpine mountain range
    .massif_h = 112.0f,      // [chosen] tall jagged snowy summit
    .snow_line = 50.0f,      // [chosen] alpine snow cap on upper mountain slopes
    .volcano_x = 216.0f, .volcano_z = -206.0f, // [chosen] NE corner basalt volcano cone
    .volcano_r = 44.0f,      // [chosen] base radius clear of tundra and plateau
    .volcano_h = 78.0f,      // [chosen] cone apex height before crater cut
    .crater_r = 10.0f,       // [chosen] glowing lava crater rim radius
    .geyser_x = 88.0f, .geyser_z = -158.0f, // [chosen] thermal geyser at conifer-lined mountain foot
    .iceberg_x = -202.0f, .iceberg_z = -208.0f, // [chosen] floating ice block in NW sea
    .lake_x = -100.0f, .lake_z = -134.0f, // [chosen] inland freshwater lake tucked between forest and hills
    .lake_rx = 28.0f, .lake_rz = 16.0f,   // [chosen] oval lake semi-axes
    .lake_bed = -2.5f,       // [chosen]
    .fall_x = -224.0f, .fall_z = -4.0f,   // [chosen] far-west waterfall cliff lip
    .fall_h = 38.0f,         // [chosen] rocky cliff height behind the waterfall
    .fall_w = 12.0f,         // [chosen] waterfall sheet width
    .pool_x = -188.0f, .pool_z = 26.0f,   // [chosen] turquoise plunge pool below the waterfall
    .desert_h = 16.0f,       // [chosen] warm sandy desert elevation east of the strait
    .oasis_x = 64.0f, .oasis_z = -112.0f, // [chosen] desert oasis pool and palm ring
    .oasis_r = 19.0f,        // [chosen] oasis grass rim radius
    .mesa_x = 86.0f, .mesa_z = -62.0f,    // [chosen] prominent central red-sandstone mesa
    .mesa_rx = 48.0f, .mesa_rz = 30.0f,   // [chosen] mesa semi-axes
    .mesa_h = 46.0f,         // [chosen] mesa flat top height (~30 m sheer walls above desert)
    .plateau_h = 44.0f,      // [chosen] far-east flat-topped sandstone plateau
    .butte_x = 226.0f, .butte_z = -150.0f, // [chosen] narrow sandstone butte on NE edge of plateau
    .butte_r = 13.0f, .butte_h = 62.0f,   // [chosen] butte spire radius and flat top
    .cave_x = 220.0f, .cave_z = -66.0f,   // [chosen] dark cave opening on east canyon wall
    .gulf_x = 228.0f, .gulf_z = 4.0f,     // [chosen] rounded eastern gulf embayment
    .dune_h = 5.5f, .dune_len = 34.0f,    // [chosen] rolling sand dunes on southern sandstone shelf
    .atoll_x = 142.0f, .atoll_z = 200.0f, // [chosen] SE coral atoll ring enclosing turquoise lagoon
    .atoll_r = 38.0f, .atoll_w = 10.0f,   // [chosen] atoll ring radius and half-width
    .tree_step = 4.5f,       // [chosen] jittered tree grid spacing
    .forest_fill = 0.78f,    // [chosen] conifer density
    .rainforest_fill = 0.85f, // [chosen] rain forest canopy density
    .jungle_fill = 0.92f,    // [chosen] jungle density
    .spawn_x = -86.0f, .spawn_z = -62.0f, // [chosen] western prairie/hill overlook facing strait & mesa
    .spawn_yaw = 0.90f,      // [chosen] looking NE across strait toward mesa, desert, mountain, volcano
};
#define DEFAULT_SCENE_PRESET 1   // [chosen] index of the movement course, scene 2

// Follower enemy, toggled with Q.
static const EnemySpec DEFAULT_ENEMIES = {
    .speed = 0.54f,        // [measured] m/s: root travel of the baked walk cycle (1.51 m per 2.8 s); other values make the feet slide
    .stop_dist = 1.6f,     // [chosen] m: stops just outside knife reach's inner edge, close enough to stab
    .spawn_radius = 8.0f,  // [chosen] m: in view around the player, a couple of seconds of walking away
    .grey_at_zero = 1.0f,  // [chosen] fully grey when hp reaches 0, so the colour alone reads the health
    // [chosen] zombie red (display 0.85 0.18 0.14), a rough dielectric: skin, not plastic
    .body = { .albedo = { 0.70f, 0.023f, 0.013f }, .roughness = 0.6f, .metallic = 0.0f, .clearcoat = 0.0f,
              .grain = GRAIN_NONE, .emit = 0.0f },
};

// Flat albedo palette: few, saturated hues, so colour bounce reads once the tracer lands.
static const Color DEFAULT_PALETTE[] = {
    { 196,  92,  38, 255 },   // rust
    {  38, 110, 128, 255 },   // teal
    { 214, 176,  74, 255 },   // ochre
    {  96, 140,  72, 255 },   // moss
    { 206, 198, 176, 255 },   // bone
    {  58,  60,  72, 255 },   // charcoal
    { 148,  54,  60, 255 },   // brick
    {  62,  78, 150, 255 },   // cobalt
};

// Surface materials, stamped per flat face by generate.c through material_faces(). Albedo is linear
// and only used by shapes that ask for it; palette shapes keep their palette colour.
// The street is everything's default: rough stone with no reflection ray worth tracing.
static const SurfaceMaterial MAT_MATTE = { { 0.5f, 0.5f, 0.5f }, 0.9f, 0.0f, 0.0f, GRAIN_NONE, 0.0f };
// [chosen] wet flagstones: the stone stays rough, a thin water film is the coat, so the sheen grows
// toward grazing angles; at 0.5 the coat's grazing Fresnel lands near the old 0.22 mirror factor
static const SurfaceMaterial MAT_WET_STONE = { { 0.5f, 0.5f, 0.5f }, 0.7f, 0.0f, 0.5f, GRAIN_SPECKLE, 0.0f };
// [chosen] a lit pane: smooth glass over its own emission (was refl 0.35 + emit 200)
static const SurfaceMaterial MAT_WINDOW = { { 0.9f, 0.8f, 0.5f }, 0.05f, 0.0f, 0.0f, GRAIN_NONE, 200.0f / 255.0f };
// [chosen] enamelled or painted steel (was refl 0.65): a dielectric paint under a full lacquer coat
static const SurfaceMaterial MAT_PAINTED_METAL = { { 0.5f, 0.5f, 0.5f }, 0.4f, 0.0f, 1.0f, GRAIN_NONE, 0.0f };
// [chosen] the lamp head: painted metal that glows by itself
static const SurfaceMaterial MAT_LAMP_HEAD = { { 0.9f, 0.8f, 0.5f }, 0.4f, 0.0f, 1.0f, GRAIN_NONE, 1.0f };
// [chosen] a plain emitter: lamps on the agora and the vertical court
static const SurfaceMaterial MAT_EMITTER = { { 0.9f, 0.8f, 0.5f }, 0.9f, 0.0f, 0.0f, GRAIN_NONE, 1.0f };
// [chosen] still water (was refl 0.75): the smoothest surface in the plaza
static const SurfaceMaterial MAT_WATER = { { 0.02f, 0.15f, 0.21f }, 0.02f, 0.0f, 0.0f, GRAIN_NONE, 0.0f };
// [chosen] polished nephrite (was refl 0.12): a soft sheen, no coat
static const SurfaceMaterial MAT_JADE = { { 0.3f, 0.5f, 0.35f }, 0.3f, 0.0f, 0.0f, GRAIN_SPECKLE, 0.0f };
// [chosen] weathered bronze (the agora's tripods and trees, was refl 0.65): a true metal, half rough
static const SurfaceMaterial MAT_BRONZE = { { 0.5f, 0.4f, 0.25f }, 0.45f, 1.0f, 0.0f, GRAIN_SPECKLE, 0.0f };
// [chosen] demo: bare oak, rough with visible rings
static const SurfaceMaterial MAT_OAK = { { 0.30f, 0.16f, 0.07f }, 0.75f, 0.0f, 0.0f, GRAIN_WOOD, 0.0f };
// [chosen] demo: varnished walnut, the same rings under a clear coat
static const SurfaceMaterial MAT_VARNISHED_WOOD = { { 0.16f, 0.08f, 0.035f }, 0.6f, 0.0f, 1.0f, GRAIN_WOOD, 0.0f };
// [chosen] demo: brushed stainless steel (F0 ~0.56), streaked along the brush direction
static const SurfaceMaterial MAT_BRUSHED_STEEL = { { 0.56f, 0.57f, 0.58f }, 0.35f, 1.0f, 0.0f, GRAIN_BRUSHED, 0.0f };
// Scene 5's terrain, one material per biome: all rough dielectrics, so the facets read by their flat
// colour and the sun's angle, and the grain only keeps a large facet from looking like a decal.
// [chosen] grass: linear green under a matte, fully diffuse surface
static const SurfaceMaterial MAT_GRASS = { { 0.16f, 0.32f, 0.10f }, 0.95f, 0.0f, 0.0f, GRAIN_SPECKLE, 0.0f };
// [chosen] sand: warm and matte; the speckle is the only structure a beach has
static const SurfaceMaterial MAT_SAND = { { 0.62f, 0.52f, 0.32f }, 0.9f, 0.0f, 0.0f, GRAIN_SPECKLE, 0.0f };
// [chosen] rock: the roughest and darkest ground, so cliffs read as shadow even facing the sun
static const SurfaceMaterial MAT_ROCK = { { 0.30f, 0.29f, 0.27f }, 0.85f, 0.0f, 0.0f, GRAIN_SPECKLE, 0.0f };
// [chosen] snow: bright, slightly less rough than rock, so the massif catches a sheen at grazing angles
static const SurfaceMaterial MAT_SNOW = { { 0.85f, 0.88f, 0.92f }, 0.6f, 0.0f, 0.0f, GRAIN_NONE, 0.0f };
// [chosen] jungle floor and canopy: deep green with a thin wet coat
static const SurfaceMaterial MAT_JUNGLE = { { 0.05f, 0.22f, 0.07f }, 0.6f, 0.0f, 0.25f, GRAIN_SPECKLE, 0.0f };
// [chosen] conifer needles: dark and matte
static const SurfaceMaterial MAT_PINE = { { 0.03f, 0.10f, 0.05f }, 0.85f, 0.0f, 0.0f, GRAIN_SPECKLE, 0.0f };
// [chosen] red sandstone: mesa walls and the canyon
static const SurfaceMaterial MAT_SANDSTONE = { { 0.50f, 0.22f, 0.12f }, 0.9f, 0.0f, 0.0f, GRAIN_SPECKLE, 0.0f };
// [chosen] volcanic ash and basalt: the darkest ground
static const SurfaceMaterial MAT_ASH = { { 0.08f, 0.07f, 0.07f }, 0.95f, 0.0f, 0.0f, GRAIN_SPECKLE, 0.0f };
// [chosen] lava: fully emissive, so it glows at any hour
static const SurfaceMaterial MAT_LAVA = { { 1.0f, 0.25f, 0.03f }, 0.5f, 0.0f, 0.0f, GRAIN_NONE, 1.0f };
// [chosen] the waterfall's sheet and the foam under it: pale and smooth
static const SurfaceMaterial MAT_FOAM = { { 0.72f, 0.84f, 0.90f }, 0.25f, 0.0f, 0.0f, GRAIN_NONE, 0.0f };
// [chosen] glacier and iceberg ice: pale cyan with a crisp specular sheen
static const SurfaceMaterial MAT_ICE = { { 0.70f, 0.88f, 0.96f }, 0.22f, 0.0f, 0.2f, GRAIN_NONE, 0.0f };
// [chosen] volcano smoke plume: matte dark ash cloud
static const SurfaceMaterial MAT_SMOKE = { { 0.26f, 0.25f, 0.26f }, 0.95f, 0.0f, 0.0f, GRAIN_NONE, 0.0f };

// The key light's radiance comes from DEFAULT_SKY; the sky fill only has to keep shadowed faces readable.
static const Lighting DEFAULT_LIGHTING = {
    .sky_gain = 1.0f,
    .exposure = 1.6f,
    .ray_step = 0,              // [chosen] 1 ray per pixel
    .bounce = 1,
    .bounce_div = 1,            // [chosen] full res: the bounce target matches the framebuffer
    .blur_mode = 4,             // [chosen] 0 off, 1 distance blur, 2 a-trous, 3 SVGF, 4 a-trous + face stop; the N key cycles it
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
    // Work list item 7: bounce ray length cap. A bounce ray that finds nothing this close returns
    // sky, and the nearest-hit walk stops here. 40 m is the smallest cap that leaves the spawn
    // view's ground bounce bit-identical (only the fogged horizon band moves, 5.8 RMSE) while
    // still cutting the half-res 16-ray walk by 0.9 ms; Wolfenstein's 20 m is faster but brightens
    // the ground bounce (see the ledger). The C key flips it and the value lives only here.
    .ray_cap = 0,               // [chosen] the uncapped bounce stays the default
    .bounce_ray_max = 40.0f,    // [chosen] m
    // Work list item 1: per-vertex GI. One sample per vertex per pass, so the noise falls as the
    // sweep advances; the budget caps what a single frame pays.
    .vgi = 0,                   // [chosen] per-pixel bounce stays the default; the V key switches to per-vertex
    .vgi_samples = 16,          // [chosen] 16 rays per vertex reads smooth at the target view; the first sweep costs ~0.7 s of frames; while the cycle moves the key the sweep keeps running at the same per-frame slice (vgi.c)
    .vgi_budget = 32768,        // [chosen] 8 rows a frame: one pass takes 7 frames at the old 120k-tri town, and a frame grows by ~0.6 ms instead of a hitch
    // Work list item 3: many small lights, recorded from the emissive faces the generator already
    // emits. The toggle is the L key; it works at any hour of the cycle.
    .lights = 0,                // [chosen] lamps off by default; L turns them on at any hour
    .light_gain = 1.0f,         // [chosen] keeps the recorded intensities readable through ACES at the target exposure
    .light_emit = 2.5f,         // [chosen] a full-strength emissive face saturates to white, as a bare bulb should
    .light_cell = 6.0f,         // [chosen] a street lamp reaches ~8 m, so 6 m cells keep 4 lights covering the ground under them
    .lamp_intensity = 24.0f,    // [chosen] a lamp head lights the ground below to ~0.7 linear, near the old sun's 0.45
    .window_radiance = 1.2f,    // [chosen] per m^2, so a 4x3 m pane reads brighter than a lamp head and lights the street
    // Work list item 4: soft sun shadow. Each shadow ray aims at its own random point on the sun's
    // disk instead of its centre, so an occluder's step spreads into a penumbra. The O key flips it.
    .soft_sun = 0,              // [chosen] the hard shadow stays the default
    .sun_radius_deg = 1.5f,     // [chosen] the real sun is 0.266 deg [doc] = ~10 cm of penumbra 10 m from the occluder; 1.5 deg gives ~0.5 m, which reads on screen
    // Work list items 5 and 12: full-frame TAA. The camera is jittered by a Halton sample each
    // frame, so every pixel becomes a multi-sample estimate, and the reprojected history averages
    // the 1-sample soft shadow and the bounce noise as well. The X key cycles off, mode 1 (the
    // item 5 resolve), mode 2 (variance clipping in YCoCg, exponential blend, Catmull-Rom history)
    // and mode 3 (4x MSAA frame, no jitter, only the shading accumulated).
    .taa_mode = 0,              // [chosen] the instant frame stays the default
    .taa_history_max = 64,      // [chosen] mode 1: 64 frames, then the 1/64 blend floor holds the image converged
    .taa_depth_tol = 0.02f,     // [chosen] 2% of view distance, the band SVGF's reprojection test already uses
    .taa_blend = 0.1f,          // [chosen] mode 2: new-frame weight, ~10-frame exponential history (the item's starting value; measured in the ledger)
    .taa_light_blend = 0.05f,   // [chosen] mode 3: deeper, because geometry edges stay on the current frame, so only the shading can lag
    .taa_var_gamma = 1.0f,      // [chosen] mode 2: one standard deviation either side of the 3x3 YCoCg mean (2.5 measured worse: the Catmull-Rom loop feeds noise back)
    .taa_edge_tol = 0.02f,      // [chosen] mode 2: a 2% view-distance step in the 3x3 switches the history fetch to one texel
    .taa_edge_ratio = 0.3f,     // [chosen] mode 3: second depth difference over the first marks a silhouette (a grazing plane measures ~0.02-0.2, a step ~1)
    // Work list item 8: reflections. generate.c stamps a SurfaceMaterial per flat face and the screen pass
    // traces one GGX-jittered ray per pixel on faces smoother than roughness 0.8. The M key flips it.
    .reflections = 0,           // [chosen] the environment estimate stays the default
    // Work list item 9: importance sampling of those lights, then ReSTIR's spatial and temporal
    // reuse. Mode 0 draws the item-3 grid's four shadow rays, so the L image and its cost stay
    // exactly what they were; the Y key cycles the modes while L is on.
    .light_sampling = 0,       // [chosen] the four nearest lights stay the default
    .light_ris_candidates = 4, // [chosen] four draws, about one shadow ray a pixel at the half-res chain; 2 is 1.0-1.5 ms cheaper in a same-session A/B and visibly grainier
    .light_ris_history = 20,   // [chosen] a temporal reservoir stops accumulating at 20 samples, so a stale history cannot pin the estimate
};

// Day-night cycle. Sky maths and colours are the oh-my-pi splash's, unchanged, so the port can be
// checked against it before any restyle.
// TODO(palette): retune the keyframes, disc and band toward baseform's own low-poly
// sacred-geometry look (jade, sandstone, lapis) once the cycle reads correctly as the splash does.
//
// Screen -> direction conversions use the splash camera at its 1920x1080 reference: focal length
// F = min(0.16 * 1920 / 15, 0.1 * 1080 / 16) * 60 = 405 px [doc, scene-shared.ts camera()], so a
// distance of x viewport heights is x * 1080 / 405 = x / 0.375 radians. Height uses d.y for the
// splash's ys (0 at the horizon, 1 at the top of the frame), so its horizon height L = 0.52 R.y
// [doc, HORIZON] turns a falloff in hgt / R.y into one in d.y by a factor 0.52.
static const SkySpec DEFAULT_SKY = {
    .ke = { -1.0f, -0.3f, -0.12f, 0.0f, 0.14f, 0.4f, 1.0f },                       // [doc, from the splash]
    .kz = { { 0.01f, 0.015f, 0.04f }, { 0.03f, 0.05f, 0.12f }, { 0.13f, 0.19f, 0.36f },
            { 0.33f, 0.41f, 0.56f }, { 0.55f, 0.64f, 0.74f }, { 0.45f, 0.6f, 0.8f },
            { 0.36f, 0.58f, 0.86f } },                                            // [doc, from the splash]
    .kh = { { 0.03f, 0.04f, 0.07f }, { 0.09f, 0.09f, 0.17f }, { 0.52f, 0.4f, 0.46f },
            { 0.95f, 0.6f, 0.42f }, { 0.95f, 0.8f, 0.62f }, { 0.82f, 0.84f, 0.86f },
            { 0.72f, 0.82f, 0.92f } },                                            // [doc, from the splash]
    .ks = { { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, { 0.7f, 0.3f, 0.25f },
            { 1.0f, 0.52f, 0.28f }, { 1.0f, 0.76f, 0.5f }, { 1.0f, 0.95f, 0.85f },
            { 1.0f, 0.98f, 0.94f } },                                             // [doc, from the splash]
    .sunrise = 6.5f, .sunset = 18.5f,   // [doc, from the splash]
    // [chosen] 24 min: one game hour per real minute, a whole day inside a play session. The sun
    // then turns 0.25 deg/s, so the temporal histories (<= 64 frames) and the per-vertex GI's
    // exponential refresh (~one sweep, ~1-2 s) trail it by well under half a degree.
    .cycle_s = 1440.0f,
    // [chosen] 17:30: el = 0.26 puts the sun 10.8 deg up on this arc, next to the old fixed sun's
    // 9.2 deg, with the splash colour (1, 0.85, 0.66) near its (1, 0.8, 0.54) ratio, so a page opens
    // close to the light the scenes were tuned under; sunset, dusk and the stars follow within minutes.
    .start_hour = 17.5f,
    .scrub_hours_s = 2.0f,              // [chosen] a whole day in 12 s while , or . is held
    .set_dir = { 0.55f, 0.0f, -0.82f }, // [chosen] the old fixed sun's azimuth, so evening shadows fall the way the scenes were built to show
    .arc_tilt_deg = 43.7f,              // [chosen] Toronto's latitude: the equinox arc, noon 46.3 deg high, never near the zenith
    .day_sst = { -0.06f, 0.12f, 0.02f },             // [doc, from the splash]
    .warm_sst = { -0.2f, -0.02f, 0.12f, 0.35f },     // [doc, from the splash]
    .moon_sst = { 0.0f, 0.15f, -0.2f, 0.0f },        // [doc, from the splash]
    .moon_peak = 0.6f,                               // [doc, from the splash]
    .sun_key_scale = 0.62f,                          // [doc, from the splash]
    .moon_key = { 1.15f, 1.25f, 1.5f },              // [doc, from the splash]
    // [derived] the old sun (14, 11.2, 7.5) is the splash's low-sun key 0.62 * KS, red 1: 14 / 0.62.
    // The old dusk moon's blue 0.62 over the full splash moon 1.5 * 0.6 gives the other.
    .sun_gain = 22.6f, .moon_gain = 0.69f,
    .sun_vis_sst = { -0.04f, 0.03f },                // [doc, from the splash]
    .star_sst = { -0.35f, -0.12f },                  // [doc, from the splash]
    .mid_sst = { 0.04f, 0.2f, 0.9f, 0.45f },         // [doc, from the splash] sunMid()
    .mist_h = { 5.6f, 6.4f, 7.6f, 10.0f, 17.8f, 18.4f, 19.2f, 20.0f },   // [doc, from the splash]
    .mist_dusk = 0.25f,                              // [doc, from the splash]
    .grad_pow = 0.55f,                               // [doc, from the splash]
    // amp 0.55 and d.y falloff 5 [doc]; azimuth falloff 2.2 per viewport height * 0.375 [derived]
    .band = { 0.55f, 5.0f, 0.825f, 0.0f },
    // [derived] edges 0.012 / 0.016 and halos 14 / 3 per viewport height, over 0.375
    .sun_disc = { 0.032f, 0.0427f, 5.25f, 1.125f },
    .sun_amp = { 1.2f, 0.45f, 0.16f, 0.3f },         // [doc, from the splash]
    // [derived] edges 0.009 / 0.012 and halos 30 / 6 per viewport height, over 0.375
    .moon_disc = { 0.024f, 0.032f, 11.25f, 2.25f },
    .moon_amp = { 1.6f, 0.45f, 0.22f, 3.0f },        // [doc, from the splash]
    .moon_col = { 0.93f, 0.95f, 1.0f },              // [doc, from the splash]
    // scales 0.035 / 0.26 of R.y over 0.52 [derived]; mixes 0.12 + 0.23 MZ [doc]
    .haze = { 0.0673f, 0.5f, 0.12f, 0.23f },
    .stars = { 0.985f, 0.5f, 4.0f, 0.33f },          // [doc, from the splash] STU
    // [derived] 5 px cells at F = 405 px = 0.01235 rad; radius 1.2 -> 0.2 px [doc], measured in
    // this frame's own pixels so a star stays one pixel at any resolution or FOV
    .star_shape = { 0.01235f, 1.2f, 0.2f, 0.0f },
    .star_col = { 0.9f, 0.93f, 1.0f },               // [doc, from the splash]
    .star_fade = { 0.02f, 0.25f },                   // [doc, from the splash]
};

// Sun key-light brightness steps the I key cycles through, for testing the noon brightness. Only
// the sun's key radiance is scaled; the moon's key, the sky fill and the exposure stay as they are.
static const float DEFAULT_SUN_BRIGHT[] = { 1.0f, 0.75f, 0.5f, 0.35f };   // [chosen] full, three quarters, half, about a third
#define DEFAULT_SUN_STEP 2   // [chosen] start at x0.50: the user found noon too bright at full (index of 0.5 in the list above)
#define SUN_BRIGHT_STEPS ((int)(sizeof(DEFAULT_SUN_BRIGHT) / sizeof(DEFAULT_SUN_BRIGHT[0])))

// Bounce rays per pixel the R key steps through: the counts step 4 of the spec measures.
static const int DEFAULT_BOUNCE_RAYS[] = { 1, 2, 4, 8, 16, 32, 64 };   // [chosen]
#define BOUNCE_RAY_STEPS ((int)(sizeof(DEFAULT_BOUNCE_RAYS) / sizeof(DEFAULT_BOUNCE_RAYS[0])))

#endif // DEFAULT_H
