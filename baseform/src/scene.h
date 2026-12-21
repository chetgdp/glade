// scene.h
// the data structures
#ifndef SCENE_H
#define SCENE_H

#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"
#include <emscripten/emscripten.h>
#include <math.h>

// Procedural surface grain, evaluated in lit.fs from world position: the style carries no textures.
typedef enum Grain { GRAIN_NONE, GRAIN_WOOD, GRAIN_BRUSHED, GRAIN_SPECKLE } Grain;

// One surface's response, authored in default.h. albedo is the colour a shape takes when it asks
// its material for one; shapes that draw from the palette keep their own colour and borrow only the
// rest. Clearcoat is a weight on a second, fixed-roughness specular layer (varnish, lacquer).
typedef struct SurfaceMaterial {
    Vector3 albedo;         // linear rgb
    float roughness;        // 0 mirror .. 1 chalk
    float metallic;         // 0 dielectric (F0 0.04) .. 1 metal (F0 = albedo, no diffuse)
    float clearcoat;        // 0..1 weight of the coat lobe
    Grain grain;
    float emit;             // 0..1: the face's albedo times this times light_emit is its radiance
} SurfaceMaterial;

// The per-face form of a SurfaceMaterial, byte for byte one RGBA8 texel of the corner map, so the upload
// is a copy. Albedo and emit already travel in the vertex colour.
typedef struct FaceMaterial {
    unsigned char roughness, metallic, clearcoat, grain;
} FaceMaterial;

// Action bits, sampled from raylib keys. BIND_* avoids raylib's KEY_* scancodes.
// Deadlock default keyboard bindings, not adapted (deadlock.wiki/Movement, keymap.io, Deadlock Bible).
enum KEYBINDS {
    BIND_FORWARD   = 1u << 0,  // W
    BIND_BACK      = 1u << 1,  // S
    BIND_LEFT      = 1u << 2,  // A
    BIND_RIGHT     = 1u << 3,  // D
    BIND_JUMP      = 1u << 4,  // Space: jump, air jump, wall jump, hold = mantle
    BIND_DASH      = 1u << 5,  // Left Shift: dash; Shift then Space in the window = dash-jump
    BIND_CROUCH    = 1u << 6,  // Left Ctrl: crouch, hold = slide, double tap in air = down dash
    BIND_ATTACK    = 1u << 7,  // left mouse: tap = swipe, hold a beat then release = stab; throws while aiming
    BIND_AIM       = 1u << 8   // right mouse held: aim the throw
};

typedef struct Player {
    Vector3 feet;           // bottom of the body; starts at (0, 0, 0)
    float eye_h;            // eye above feet; 1.7 standing, so the eye starts at (0, 1.7, 0)
    float yaw;              // radians, +right
    float pitch;            // radians, +up, starts at 0.10
    Vector3 vel;            // m/s
    Vector3 prev_eye;       // eye at the previous tick, for render interpolation
} Player;

typedef struct FrameInput {
    float mouse_dx;         // counts, copied from window.__lookX and cleared there
    float mouse_dy;         // counts, copied from window.__lookY and cleared there
    enum KEYBINDS keys;     // held
    enum KEYBINDS pressed;  // went down since the last movement tick (kept until a tick consumes it)
    enum KEYBINDS released; // went up since the last movement tick
    int pointer_locked;
    float dt;               // seconds, clamped to 0.1
    int width, height;
} FrameInput;

typedef struct SourceMouse {
    float m_filter;         // 0
    int   customaccel;      // 0
    float sensitivity;      // 1.0, about 26 cm/360 at 1600 DPI
    float m_yaw;            // 0.022 deg/count
    float m_pitch;          // 0.022 deg/count
    float cl_pitchdown;     // 89
    float cl_pitchup;       // 89
    float prev_x;           // only used when m_filter is on
    float prev_y;
} SourceMouse;

typedef struct View {
    float default_fov;      // 90 horizontal at 4:3
    float fov_h_deg;
    float fov_v_deg;        // raylib's fovy
    float aspect;
} View;

#define HU 0.0254f          // 1 hammer unit ~ 1 inch ~ 0.0254 m (deadlock.wiki/Movement)

// Movement parameters. Tags:
//   [doc]     documented Deadlock value, source named
//   [derived] computed from documented values
//   [chosen]  no Deadlock number found; picked for this demo
//   [Source1] Source SDK 2013 gamemovement default; Deadlock's own value is not public
// Hero-dependent stats are Seven (hero_gigawatt), dash bucket 2. Not blended with other heroes.
typedef struct MoveParams {
    float tick_dt;               // [chosen] 1/128 s (U cycles 128/32/64 Hz). Every timer is in seconds; the wiki's 64 Hz tick counts (28 = 0.44 s, 9 = 0.14 s) are converted once
    // walk / air
    float move_speed;            // [doc] 6.7 m/s, Seven (deadlock.wiki/Seven)
    float sprint_speed;          // [doc] 1.8 m/s, Seven. <= 2.5 so added at once (wiki Move Speed); no combat here, so always on
    float crouch_speed;          // [doc] 4.8 m/s, all heroes but Grey Talon/Warden (wiki Move Speed)
    float sv_friction;           // [Source1] 4
    float sv_stopspeed;          // [Source1] 100 u
    float sv_accelerate;         // [Source1] 10
    float sv_airaccelerate;      // [Source1] 10; wiki: Deadlock air strafing is weaker, cvar values unknown
    float air_speed_cap;         // [Source1] 30 u (GetAirSpeedCap)
    float air_drag;              // [doc] 0.2; form v *= 1 - k*dt on horizontal speed is [chosen]
    // jump
    float jump_speed;            // [doc] 295 u/s peak (deadlock.wiki Jumping)
    float jump_height;           // [doc] 45 u max height
    float gravity;               // [derived] jump_speed^2 / (2 * jump_height) = 24.56 m/s^2; not a Valve constant
    // stamina
    float stamina_max;           // [doc] 3 bars, Seven
    float stamina_cooldown;      // [doc] 4.5 s per bar, Seven
    // dash
    float ground_dash_time;      // [doc] 0.68 s, bucket 2 (wiki Dashing, hero_gigawatt)
    float air_dash_time;         // [doc] 0.47 s, bucket 2
    float ground_dash_speed;     // [derived] 10 m / 0.68 s = 14.71 m/s = 579 u/s, equal to the doc bucket-2 peak
    float air_dash_speed;        // [derived] 8 m / 0.47 s = 17.02 m/s (doc air dash distance 8 m, wiki Stamina)
    float air_dash_cap;          // [doc] ~700 u/s directional cap (wiki Strafe Dashing)
    // dash-jump
    float dash_jump_open;        // [doc] 0.30 s after dash start (Valve Minor Update 06-30-2026)
    float dash_jump_close;       // [doc] 0.55 s (window 0.25 s)
    float dash_jump_hspeed;      // [doc] 813 u/s, prior momentum discarded (wiki Dash Jumping)
    float dash_jump_vspeed;      // [doc] 425 (Valve 06-30-2026; units not named, read as u/s)
    float dash_jump_air_control; // [doc] +30% air control (Valve 03-06-2026)
    float dash_jump_air_control_time; // [doc] 0.25 s
    // slide
    float slide_speed;           // [chosen] 300 u/s floor at slide start; the slide has no friction (ULTRAKILL rule per user)
    float slide_jump_hspeed;     // [chosen] 550 u/s floor on jumping out of a slide (mini dash jump per user)
    float slide_chain_gain;      // [user] +50 u/s per chained slide jump
    float slide_chain_window;    // [user] half beat (0.234375 s) on the ground to start the next slide, so Ctrl need not land on the exact tick
    float stand_eye_h;           // 1.7 m, the spawn eye height
    float crouch_eye_h;          // [chosen] 1.1 m
    float eye_h_rate;            // [chosen] 6 m/s crouch transition
    // down dash
    float down_dash_window;      // [doc] second tap within 28 ticks at 64 Hz = 0.4375 s (wiki Dashing)
    float down_dash_cost;        // [doc] 0.5 stamina, once per jump
    float down_dash_speed;       // [chosen] = air_dash_speed
    // wall jump (velocity is set, not bounced: no restitution)
    float wall_reach;            // [chosen] 0.3 m gap from the body to a wall
    float wall_jump_cost;        // [doc] 0 for the first per airtime, 0.5 after (wiki Wall Jumping)
    float wall_fatigue_time;     // [doc] 1.25 s
    float wall_fatigue_min;      // [chosen] vertical scale at full fatigue
    float wall_hold_beats;       // [chosen] beats a wall hold keeps the player at a fixed height
    float wall_slip_speed;       // [chosen] m/s fall speed cap once the hold ends
    float wall_launch_speed;     // [chosen] vertical speed; horizontal = input (into-wall part removed) * this, so away input is 45 deg up
    // mantle
    float mantle_max_h;          // [doc] 160 u ledge height (wiki Mantling, EMantle128 bucket)
    float mantle_reach;          // [chosen] 0.6 m from the body to the ledge
    float mantle_glide_speed;    // [doc] ~550 u/s out of a Mantle Glide (wiki Mantle Glide)
    // knife
    float beat;                  // [chosen] 60/128 s: 128 bpm, a whole number of ticks at 32, 64 and 128 Hz
    float knife_speed;           // [chosen] m/s, straight line, no drop
    float knife_cooldown_beats;  // [chosen] wait after the knife is back before the next throw
} MoveParams;

enum MoveMode { MODE_WALK, MODE_MANTLE };

typedef struct MoveState {
    enum MoveMode mode;
    int grounded;
    int crouching;
    int sliding;
    int slide_chain;        // last jump left a slide; ends after slide_chain_window on the ground without sliding
    float slide_chain_t;
    int crouch_stored;      // Ctrl held before going airborne or dashing: no slide until released (wiki Crouch Storage)
    float stamina;          // bars
    int tick;               // movement tick counter (tick_dt apart); only differences times tick_dt are used
    float accum;            // frame time not yet simulated
} MoveState;

typedef struct Dash {
    int active;
    int ground;             // 1 ground dash, 0 air dash
    int jump_locked;        // Space outside the window locks the dash-jump out for this dash
    float miss_feedback_t;  // seconds left of the missed dash-jump color on the stamina bars
    float t;
    Vector3 dir;
    float along_before;     // air dash: speed along dir before the dash
} Dash;

typedef struct Air {
    int jumps, dashes, down_dashes, wall_jumps;   // used this airtime
    float wall_fatigue;     // seconds left
    int last_crouch_tick;   // first tap of a down dash
    int from_dash_jump;     // this airtime started with a dash jump
    float air_control_t;    // seconds left of dash-jump air control
    float wall_hold_t;      // seconds spent holding a wall since the last landing or wall jump
} Air;

typedef struct Slide {
    float t;
} Slide;

enum KnifeState { KNIFE_READY, KNIFE_FLYING, KNIFE_STUCK, KNIFE_RETURNING, KNIFE_AWAY };

typedef struct Knife {
    enum KnifeState state;
    Vector3 pos, prev_pos;  // tip; prev_pos is the previous tick, for render interpolation
    Vector3 dir;            // unit; fixed at the throw, faces the flight while returning
    Vector3 from;           // where the return flight started
    float t;                // seconds since the knife left the hand (a throw's release, a melee's start)
    float throw_t;          // seconds since a throw was started, while the arm winds up with the knife still in hand; 0 else
    float back;             // t at which it is back in hand; counted from the hit: wall 4, body 3, crit 2
    float ret_t0;           // t at which the return flight started
    float hold_t;           // seconds the attack button has been held, -1 when up
    unsigned char crit;     // Juggler: a crit hit skips the cooldown
    unsigned char melee;    // 0 none, 1 swipe, 2 stab; the knife stays in hand
    // Held knife in view space (right, up, forward from the eye). The draw rebuilds it on the
    // frame's camera; blending world positions per tick lags the camera by up to a tick when turning.
    Vector3 view, prev_view, view_dir;
    unsigned char held;     // 1 when the last tick placed the knife in hand
} Knife;
#define KNIFE_RELEASE 0.067f     // [measured] s from the throw's press to the knife leaving the hand: frame 4 of the 5 the reference's hand takes to whip out (rec 22.10 s)
#define KNIFE_SWIPE_REACH 2.0f   // [chosen] m
#define KNIFE_STAB_REACH 2.5f    // [chosen] m
#define KNIFE_DMG_SWIPE 20       // [chosen] a crit doubles every hit
#define KNIFE_DMG_STAB 40        // [chosen]
#define KNIFE_DMG_THROW 50       // [chosen] a crit doubles it, so a thrown crit does 100

// Follower enemy, toggled on with Q: red box body with a pyramid crit zone on top. It walks toward
// the player along the ground and disappears when its HP reaches 0.
typedef struct Enemy {
    Vector3 feet;
    Vector3 face;           // unit ground direction the body faces: toward the player
    float anim_t;           // s into the dance loop, advanced per tick so hits match the drawn pose
    unsigned char live;     // 0 = gone (killed, or toggled off)
    int hp;
    float hit_t;            // seconds left on the white hit flash
} Enemy;
#define MAX_ENEMIES 1       // Q spawns one

typedef struct Enemies {
    Enemy items[MAX_ENEMIES];
    int on;                 // the Q toggle: 1 while the enemy exists
} Enemies;

// Tunables of the follower enemy (DEFAULT_ENEMIES in default.h).
typedef struct EnemySpec {
    float speed;            // m/s toward the player
    float stop_dist;        // m, centre to centre: it stops closing in at this distance
    float spawn_radius;     // m in front of the player where it appears
    float grey_at_zero;     // 0..1, how far the body colour moves toward grey at 0 hp
    SurfaceMaterial body;          // the bone capsules' one material, raster and traced alike
} EnemySpec;
#define ENEMY_HP 100        // [chosen]
#define ENEMY_BODY_H 1.75f  // m, Celery Man's height, for the ground collision capsule

// Celery Man body pose (celery.c): world-space skin matrices (3x4 row-major) and joint positions.
typedef struct CeleryPose {
    float skin[30][12];
    Vector3 joint[30];
} CeleryPose;

typedef struct Mantle {
    Vector3 start, target, dir;
    float t, duration;
} Mantle;

// Day-night cycle, ported from the oh-my-pi splash sky (packages/webgui/src/splash/sky.ts and the
// sky() function of glsl/main.frag). The splash draws its sky in screen space; here every screen
// quantity is re-expressed per view direction: height is d.y, the dusk band's horizontal offset is
// the azimuth difference, and the discs and halos are angular radii. SKY_KEYS keyframes indexed by
// the splash's sun elevation parameter el = sin(pi * phase / 12), -1 at midnight, 1 at noon.
#define SKY_KEYS 7
typedef struct SkySpec {
    float ke[SKY_KEYS];         // [doc] keyframe elevations (sky.ts KE)
    Vector3 kz[SKY_KEYS];       // [doc] zenith colour per keyframe, display space (KZ)
    Vector3 kh[SKY_KEYS];       // [doc] horizon colour per keyframe (KH)
    Vector3 ks[SKY_KEYS];       // [doc] sun colour per keyframe (KS)
    float sunrise, sunset;      // [doc] hours; phase 0..12 is the day, 12..24 the night (sunPhase)
    float cycle_s;              // [chosen] real seconds for one 24 h cycle
    float start_hour;           // [chosen] hour the page opens at
    float scrub_hours_s;        // [chosen] hours per real second while a scrub key is held
    Vector3 set_dir;            // [chosen] horizontal direction the sun sets toward (and rises opposite)
    float arc_tilt_deg;         // [chosen] the arc's plane leans this far from vertical; noon sits 90 - this high
    // Key light (sky.ts skyAt): the sun while day > day_key, else the moon.
    Vector3 day_sst;            // [doc] day = smoothstep(x, y, el); z = day amount above which the sun is the key
    Vector4 warm_sst;           // [doc] warm = sst(x, y, el) * (1 - sst(z, w, el))
    Vector4 moon_sst;           // [doc] moon = sst(x, y, mel) * (1 - sst(z, w, el)) * moon_peak
    float moon_peak;            // [doc] 0.6
    float sun_key_scale;        // [doc] key colour = ks * this * day (0.62)
    Vector3 moon_key;           // [doc] key colour = this * moon (1.15, 1.25, 1.5)
    float sun_gain, moon_gain;  // [derived] splash key colour -> baseform linear radiance (see default.h)
    Vector2 sun_vis_sst;        // [doc] disc visibility = sst(x, y, el) (SP.z)
    Vector2 star_sst;           // [doc] stars = 1 - sst(x, y, el) (MP.w)
    Vector4 mid_sst;            // [doc] sunMid = sst(x, y, el) * sst(z, w, el)
    float mist_h[8];            // [doc] mist window hours: morning ma1..ma4, dusk mp1..mp4 (MIST)
    float mist_dusk;            // [doc] dusk mist amount (MIST.dm)
    // Shader shape terms (main.frag sky()); angles in radians, falloffs per radian.
    float grad_pow;             // [doc] horizon -> zenith mix exponent on d.y
    Vector4 band;               // [doc]/[derived] dusk band: amp, falloff on d.y, falloff on azimuth, unused
    Vector4 sun_disc;           // [derived] disc inner edge, outer edge, near halo falloff, far halo falloff
    Vector4 sun_amp;            // [doc] disc, near halo, far halo, halo dim at mid sun
    Vector4 moon_disc;          // [derived] as sun_disc
    Vector4 moon_amp;           // [doc] disc, near halo, far halo, overall gain
    Vector3 moon_col;           // [doc] moon disc colour
    Vector4 haze;               // [doc]/[derived] haze scale clear, scale misty (on d.y), mix clear, mix misty
    Vector4 stars;              // [doc] threshold, twinkle rate min, max, steady fraction (STU)
    Vector4 star_shape;         // [derived]/[doc] cell size rad, outer and inner radius px, unused
    Vector3 star_col;           // [doc]
    Vector2 star_fade;          // [doc] stars fade in with sst(x, y, d.y)
} SkySpec;

// The std140 block every fragment program reads as `uniform Sky` (common.fs). Each vec3 shares its
// 16-byte slot with one float, so the C mirror is plain floats in the same order.
typedef struct SkyBlock {
    float key_dir[3], sun_vis;
    float key[3], moon_vis;
    float sun_dir[3], warm;
    float moon_dir[3], stars;
    float zc[3], mist;
    float hc[3], sun_mid;
    float sc[3], time;
    float sun_disc[4], sun_amp[4], moon_disc[4], moon_amp[4];
    float moon_col[4], band[4], haze[4], star[4], star_shape[4], star_col[4];
} SkyBlock;

// Per-frame cycle state. hour advances with real time unless paused; block is what the GPU sees.
typedef struct Sky {
    float hour;             // 0..24
    int paused;             // the J key flips it
    int scrubbing;          // a scrub key was held this frame: temporal histories restart
    float time;             // s since start, for star twinkle
    float el;               // the splash elevation parameter of the sun, for the HUD and the caches
    int sun_step;           // index into DEFAULT_SUN_BRIGHT; the I key cycles it (0 = 1.0, the default)
    SkyBlock block;
} Sky;

// Sun, sky and one-bounce lighting. The key light (sun by day, moon by night) and the sky colours
// come from the day-night cycle above, once per frame.
typedef struct Lighting {
    float sky_gain;         // [chosen] share of the sky radiance that reaches a surface; the rest is the sun's
    float exposure;         // [chosen] ACES input scale, kept under the white shoulder so faces keep their colour
    int ray_step;           // index into DEFAULT_BOUNCE_RAYS; the R key cycles it
    int bounce;             // 1 traced bounce, 0 flat sky ambient; the B key flips it
    int bounce_div;         // bounce target is the framebuffer divided by this: 1 full, 2 half, 4 quarter; the H key cycles it
    int blur_mode;          // bounce filter: 0 off, 1 distance blur, 2 a-trous, 3 SVGF, 4 a-trous with the face stop; the N key cycles it
    int blur_radius_px;     // [chosen] distance blur: screen pixels each side, divided by bounce_div into bounce texels
    int atrous_passes;      // a-trous passes: step sizes 1, 2, 4, ... in bounce texels
    float atrous_sigma_n;   // a-trous normal edge stop, exponent on dot(centre, tap) normal
    float atrous_sigma_z;   // a-trous depth edge stop, in units of the per-step depth gradient
    float atrous_sigma_l;   // a-trous luminance edge stop; 0 disables the weight
    int noise_mode;         // bounce ray noise: 0 IGN, 1 legacy blue map, 2 shifted Hammersley; the G key cycles it
    int bounce_shadow_stride; // [chosen] 1 in this many bounce hits traces its sun shadow ray; 1 = all
    int path_trace;         // 1 replaces the one-bounce estimate with a multi-bounce path trace; the P key flips it
    int path_max_bounces;   // path trace: cosine continuations after the first bounce, NEE at every hit
    // Work list item 3: many small lights. The generator records every emissive face it already
    // emits (lamp heads, windows) as one point light, a grid over the town stores the nearest few
    // per cell, and the shading pass samples each with a shadow ray. The sky and the key light come
    // from the day-night cycle in both sets, so the toggle only switches the lamps and windows.
    int lights;             // 1 = light grid (lamps and windows); the L key flips it
    int lamp_override;      // the vertical arena: 0 follow the day-night cycle, 1 forced on, 2 forced off (L cycles)
    float light_gain;       // [chosen] linear multiplier on the grid's irradiance
    float light_emit;       // [chosen] an emissive face's albedo times this is its emitted radiance
    float light_cell;       // [chosen] light grid cell size, m
    float lamp_intensity;   // [chosen] a lamp head's emitted radiance * head area
    float window_radiance;  // [chosen] linear radiance per m^2 of window, times the window area
    // Work list item 4: soft sun shadow. The sun is a disk of finite angular size, so every shadow
    // ray aims at its own random point on it and a silhouette's step becomes a penumbra. Only the
    // shadow-ray direction changes, so it composes with every other mode; the O key flips it.
    int soft_sun;           // 1 = shadow rays sample the sun's disk, 0 = the hard centre ray
    float sun_radius_deg;   // angular radius of the sun's disk, degrees
    // Work list item 5: full-frame TAA. The camera is jittered by a Halton sample each frame and
    // the whole frame is reprojected through the previous view-projection, so edges are
    // anti-aliased and the 1-sample soft shadow and the bounce noise average out. The history is
    // clamped to the current 3x3 neighbourhood, so a moving camera cannot smear it.
    // Work list item 12: the X key cycles four TAA modes. 0 is the instant frame, 1 is work list
    // item 5's resolve, 2 replaces its min/max clamp with variance clipping, 3 drops the camera
    // jitter for a 4x MSAA frame and accumulates only the shading.
    int taa_mode;           // 0 off, 1 full-frame TAA, 2 variance-clip TAA, 3 MSAA + lighting accumulation
    int taa_history_max;    // mode 1: cap on the accumulated frames; also the floor on the new sample's weight
    float taa_depth_tol;    // reprojection is valid while the previous view distance agrees within this fraction
    float taa_blend;        // mode 2: weight of the current frame in the exponential history
    float taa_light_blend;  // mode 3: same, but only the shading is temporal so it can be deeper
    float taa_var_gamma;    // mode 2: variance clip half-width in standard deviations, in YCoCg
    float taa_edge_tol;     // mode 2: relative view-distance step that switches the history fetch to one texel
    float taa_edge_ratio;   // mode 3: second depth difference over the first; a plane ramps, a silhouette steps
    // Work list item 7: bounce ray length cap. A bounce ray that finds no surface within this
    // distance is a miss, so it returns sky instead of the far town; the cap also bounds the
    // nearest-hit walk, which is where the frame time is. Fog hides most of what it drops. The C
    // key flips it and the value only lives in default.h.
    int ray_cap;            // 1 = bounce rays stop at bounce_ray_max, 0 = uncapped
    float bounce_ray_max;   // [chosen] metres a bounce ray or path segment may travel before it counts as a miss
    // Work list item 8: reflections. One GGX-jittered ray per pixel on faces whose material is
    // smoother than roughness 0.8, weighted by Fresnel times (1 - roughness). The ray programs are
    // compiled on the first toggle, so a page that never asks for them never pays the compile.
    int reflections;        // 1 = trace the reflection ray, 0 = the environment estimate only
    // Work list item 9: importance sampling of the item-3 lights, then ReSTIR spatial and temporal
    // reuse. Every light is a candidate instead of only the four nearest to the town cell, and the
    // screen pass traces one shadow ray for the reservoir's winning light instead of four rays for
    // the cell's four. Mode 0 keeps the grid untouched, so the L toggle's own image and cost do not
    // move; the Y key cycles the modes.
    int light_sampling;     // 0 grid 4, 1 RIS over the cell's 8, 2 + spatial reuse, 3 + temporal reuse
    int light_ris_candidates; // [chosen] candidate lights a half-res reservoir draws each frame
    float light_ris_history;  // [chosen] cap on the samples a temporal reservoir may accumulate
    // Per-vertex GI (work list item 1): one bounce estimate per welded mesh vertex in a texture,
    // interpolated across the face by the world vertex shader. The V key flips it; it replaces the
    // per-pixel bounce of every pass, so H (bounce res) and N (bounce filter) do nothing while on.
    int vgi;                // 1 traced per-vertex light, 0 the per-pixel bounce
    int vgi_samples;        // rays per mesh vertex, one per pass over the mesh
    int vgi_budget;         // mesh vertices traced per frame, so one frame stays bounded
    // SVGF temporal accumulation: per-pixel exponential history weight and its rejection rules.
    float svgf_alpha_min;   // [chosen] floor on the new sample's weight, so the history forgets in ~1/alpha frames
    float svgf_history_max; // [chosen] cap on the accumulated sample count, in frames
    float svgf_reject_k;    // [chosen] history is dropped when the new luma leaves this many standard deviations
    float svgf_reset_k;     // [chosen] a sample this many standard deviations out is a lighting change, not a firefly
    float svgf_moment_alpha; // [chosen] fixed blend rate of the variance estimate, independent of the colour history
    float svgf_var_floor;   // [chosen] variance floor, keeps the rejection test meaningful on a flat region
    float svgf_depth_tol;   // [chosen] previous view-distance tolerance, relative to distance, for valid reprojection
    float svgf_normal_tol;  // [chosen] minimum dot between current and previous normal for valid reprojection
    float svgf_sigma_l;     // [chosen] a-trous luminance edge stop, in accumulated-luma standard deviations
} Lighting;

// Side of the blue noise map; the pattern repeats every this many pixels.
#define BLUE_NOISE_SIZE 64

// Shape of the generated town. The generator fills in this order and stops at the budget.
typedef struct SceneSpec {
    int triangle_budget;    // [chosen] PS2 range is 50-150k total; the budget stops the generator
    int seed;               // [chosen] fixed, so every run and every machine builds the same town
    int blocks_x;           // [chosen] city blocks across
    int blocks_z;           // [chosen] city blocks along the street the player spawns in
    float block_size;       // [chosen] m, building footprint allowance
    float street_width;     // [chosen] m, street between blocks
    float ground_cell;      // [chosen] m, ground grid cell; the ground is the first thing the budget pays for
    int layout;             // SCENE_TOWN, SCENE_MOVEMENT, SCENE_AGORA, SCENE_VERTICAL or SCENE_MAP
} SceneSpec;

// What generate_world builds for a preset: the procedural town, the movement test course, the jade
// agora (scene 3), the vertical court (scene 4) or the heightfield island map (scene 5).
enum SceneLayout { SCENE_TOWN, SCENE_MOVEMENT, SCENE_AGORA, SCENE_VERTICAL, SCENE_MAP };

// Scenes the 1-5 keys switch between: the small town, the movement test course, the jade agora, the
// vertical court, then the island map.
#define SCENE_PRESETS 5

// Scene 3, the jade agora: a movement sandbox in Liangzhu cong/bi geometry. Its layout is fixed in
// generate.c; these are the numbers the layout is measured from. Plan axes: +x east, -z north, the
// spawn at the origin looks north up the stem street. Sources: /workspace/scene6_refs/SYNTHESIS.md
// on the box (not in the repo).
typedef struct AgoraSpec {
    float street_w;         // m, both main streets
    float stem_n, stem_s;   // m, z where the stem street meets the cross street, and its south gate
    float cross_half;       // m, half length of the cross street
    float tier_h;           // m, one terrace tier; under mantle_max_h so every tier mantles
    float terrace_w, terrace_d;   // m, the lowest terrace tier
    float tier_inset_x, tier_inset_z;   // m, each tier steps in by this much on every side
    float ramp_s, ramp_n, ramp_e, ramp_w;   // m, the four terrace ramps (Xibeigang M1001's unequal 亞 ramps)
    float cong_w;           // m, the great cong's square
    float cong_h_ratio;     // height / width of the great cong
    float cong_bore_ratio;  // bore diameter / width
    float slot_w;           // m, the four vertical grooves cut through the great cong's walls
    float tall_w;           // m, a tall cong's top width
    float tall_ratio;       // height / width of a tall cong
    int tall_sections;      // stacked rings on a tall cong
    float tall_taper;       // bottom width / top width
    float bi_hole;          // hole / outer diameter of the standing bi gates
    float ring_in, ring_out, ring_y;   // m, the bi ring track around the great cong; ring_y is its top
    float court_half;       // m, the walled court's inner half width
    float wall_h, wall_t;   // m, the court walls
    float gate_mid, gate_side, gate_pier;   // m, 一门三道: centre passage, side passages, piers
    float stoa_h, stoa_w, stoa_bay;   // m, roof top, depth and pier spacing of the stoas
    float dam_h, dam_top, dam_side_deg, dam_end_deg;   // the diagonal dam across the field
    float rampart_h, rampart_top, rampart_deg;   // the outer earthen rampart
    float rampart_x, rampart_s, rampart_n;   // m, its crest lines: x = +-rampart_x, z = rampart_s; hills from rampart_n
    float plinth_pitch;     // m, spacing of the bronze ding plinths along the streets
    // Flat ground colours, one per material area. They colour the existing ground cells and top
    // faces; no decal or extra geometry is added.
    Color ground_dirt;      // packed earth: the open bhop field and the ground inside the rampart
    Color ground_outside;   // earth beyond the rampart
    Color ground_street;    // grey stone: the stem and cross streets
    Color ground_forum;     // grey stone: the forum piazza
    Color ground_yard;      // the north-east courtyard's floor
    Color ground_court;     // the cong court's gravel floor
    Color ground_roof;      // the stoa roof lanes
    Color ground_dam;       // the diagonal dam
    Color ground_terrace;   // the terrace tiers and their ramps
} AgoraSpec;

// Scene 4, the vertical court: a compact 64 x 64 m block stacked in four levels (the ground and three tiers
// of tier_h), with a narrow street cut through it and a ricochet court at its centre. Layout in generate.c;
// the spawn at the origin, the street along z. The east half is the plan, the west half is the same plan
// turned 180 degrees about the spawn. Every colour is one flat material colour.
typedef struct VerticalSpec {
    float half;             // m, half the footprint
    float tier_h;           // m, one level; under mantle_max_h so every tier mantles
    float street_half;      // m, half the street's width (x)
    float court_half;       // m, half the ricochet court
    float shop_out;         // m, x where the street-side terraces end
    float spine_in;         // m, x where the rooftop lane starts (it runs to the perimeter)
    float gap;              // m, the jump gaps in the rooftop lanes
    float ramp_deg;         // degrees, slope of the ramps
    float wall_t, wall_h;   // m, perimeter wall
    float pillar_at, pillar_w;   // m, court pillar centre offset (each axis) and width
    float bridge_z, bridge_w, bridge_t;   // m, bridge centre z, width along z, deck thickness
    Color ground_street, ground_court, ground_earth;
    Color col_low, col_mid, col_high, col_pillar, col_wall, col_bridge;
    // Lights, recorded in the lamp light grid: on with the L key. Each emitter is one glowing block, drawn
    // but not collided, so nothing new stands in the player's way.
    float light_w;          // m, side of a glowing block
    float light_h;          // m, height of a glowing block
    float light_clear;      // m, the point light sits this far off its block, in the open
    float lane_inset;       // m, roof-lane lights sit this far in from each lane edge
    float lane_from_gap;    // m, roof-lane lights sit this far back from the gap edge they mark
    float pillar_light, bridge_light, lane_light;   // emitted radiance * block area, as lamp_intensity
    Color light_warm, light_lane;
    // Night fade: the lights follow the sun's elevation (Sky.el) on their own.
    float lamp_el_on;       // sun elevation where the lights start to come on at dusk (and are fully off after dawn)
    float lamp_el_full;     // sun elevation where they are fully on; the fade is a smoothstep between the two
} VerticalSpec;

// Scene 5, the island map: 512 x 512 m of heightfield holding thirteen biomes. West of the river:
// rolling hills, a lake, a forest on a raised shelf whose cliff carries a waterfall into the lake,
// and a jungle in the south. East of it: a desert with mesas, a canyon and a dune field. North: a
// snowy massif and a volcano. The river runs from the massif to the south coast; sea and four
// islands surround the land. The plan axes are the other scenes': +x east, -z north, sea level
// y = 0. The heightfield is the ground and the collision floor at once: the generator writes it and
// collision.c samples the same two planes per cell. The sea, river and lake are one plane at sea level.
typedef struct MapSpec {
    float half;             // m, the map runs -half..half in x and z
    float cell;             // m, heightfield facet; 4 m is 128 x 128 cells, 32768 triangles
    float sea_level;        // m, the water plane
    float sea_bed;          // m, where the heightfield bottoms out beyond the coast
    float rock_slope;       // n.y below it is bare rock (0.80 is about 37 degrees)
    float strait_x;         // m, base x of the central strait/channel
    float strait_w;         // m, width of the central strait
    float massif_x, massif_z; // m, main snowy mountain massif centre
    float massif_h;         // m, peak height of the mountain massif
    float snow_line;        // m, above it a mountain facet is MAT_SNOW
    float volcano_x, volcano_z; // m, NE volcano cone centre
    float volcano_r;        // m, volcano base radius
    float volcano_h;        // m, volcano cone apex height before crater cut
    float crater_r;         // m, volcano crater rim radius
    float geyser_x, geyser_z; // m, thermal geyser at foot of mountain
    float iceberg_x, iceberg_z; // m, floating iceberg in NW sea
    float lake_x, lake_z;   // m, inland freshwater lake centre
    float lake_rx, lake_rz; // m, lake semi-axes
    float lake_bed;         // m, lake floor
    float fall_x, fall_z;   // m, waterfall lip x and z
    float fall_h, fall_w;   // m, waterfall cliff height and stream width
    float pool_x, pool_z;   // m, waterfall plunge pool centre
    float desert_h;         // m, desert floor elevation
    float oasis_x, oasis_z; // m, desert oasis centre
    float oasis_r;          // m, oasis green rim radius
    float mesa_x, mesa_z;   // m, signature central mesa centre
    float mesa_rx, mesa_rz; // m, mesa semi-axes
    float mesa_h;           // m, mesa flat top elevation
    float plateau_h;        // m, eastern plateau flat top elevation
    float butte_x, butte_z; // m, NE sandstone butte centre
    float butte_r, butte_h; // m, butte radius and flat top elevation
    float cave_x, cave_z;   // m, canyon east-wall cave mouth
    float gulf_x, gulf_z;   // m, eastern gulf embayment centre
    float dune_h, dune_len; // m, sand dune crest height and wavelength
    float atoll_x, atoll_z; // m, SE atoll & lagoon centre
    float atoll_r, atoll_w; // m, atoll ring radius and half-width
    float tree_step;        // m, jittered grid spacing for trees
    float forest_fill;      // 0..1, conifer fill in forest
    float rainforest_fill;  // 0..1, canopy fill in rain forest
    float jungle_fill;      // 0..1, dense canopy fill in jungle
    float spawn_x, spawn_z; // m, player spawn on western prairie/hill overlook
    float spawn_yaw;        // rad, 0 = north, positive towards east
} MapSpec;

// The region mask's values: every landform and water body on the map.
enum Biome {
    BIOME_SEA, BIOME_RIVER, BIOME_LAKE, BIOME_LAGOON, BIOME_WATERFALL,
    BIOME_FOREST, BIOME_HILLS, BIOME_PRAIRIE, BIOME_RAINFOREST, BIOME_JUNGLE,
    BIOME_SWAMP, BIOME_MARSH, BIOME_BEACH, BIOME_BASIN,
    BIOME_SNOW, BIOME_GLACIER, BIOME_TUNDRA, BIOME_VOLCANO, BIOME_LAVA,
    BIOME_DESERT, BIOME_OASIS, BIOME_MESA, BIOME_CANYON, BIOME_DUNES,
    BIOME_DELTA, BIOME_ISLAND, BIOME_COUNT
};

// Brute force tests every triangle per ray; above this count one frame could stall the GPU
// long enough for the browser to drop the context.
#define BRUTE_FORCE_MAX_TRIS 1024

// Brute force is for the shadow comparison only: bounce rays through it would multiply that
// cost by the ray count, so brute force and off both fall back to the flat sky ambient.
enum TraceMode { TRACE_BVH, TRACE_BRUTE, TRACE_OFF };

// Texture units for the half-resolution bounce and the blue noise map, after NODE_UNIT and TRI_UNIT.
#define HALF_UNIT 3
#define BLUE_UNIT 4
#define AUX_UNIT 5              // normal + distance plane of the half-resolution bounce
#define NOISE_UNIT 6            // second blue noise map for the 2D per-pixel jitter
#define VAR_UNIT 7              // SVGF variance, sampled by the a-trous variant
#define HIST_UNIT 8             // previous accumulated bounce colour, sampled by the temporal pass
#define MOMENT_UNIT 9           // previous luminance moments, sampled by the temporal pass
#define PRAUX_UNIT 10           // previous normal + view distance, for reprojection rejection
#define VGI_UNIT 11             // per-vertex bounce light, sampled by the world vertex shader
#define VGI_MAP_UNIT 12         // corner-to-vertex map, sampled by the same vertex shader
#define VGI_RAW_UNIT 13         // vertex-to-corner map, sampled by the per-vertex tracer
#define FACE_UNIT 14            // face id plane of the half-resolution bounce, sampled by the face-aware filter
#define FACE_MAP_UNIT 15        // corner-to-face map, sampled by the face pass's vertex shader
// The per-corner material, read by the screen pass's vertex shader. That pass runs after the half
// target's filters, and the face-aware filter is the only program that samples FACE_UNIT, so the
// map borrows that slot and is bound just before the screen pass draws.
#define MAT_MAP_UNIT FACE_UNIT
// Work list item 3 reuses the two units the other passes leave alone: WebGL2 guarantees only 16
// texture units, and no single program samples a light grid, an a-trous aux plane and a variance
// texture at once. main.c rebinds the lights after the filter chain for the same reason.
#define LIGHT_GRID_UNIT 8       // light indices, one texel per grid cell
#define LIGHT_DATA_UNIT 9       // light records, two texels per light
// Work list item 9: the reservoir chain runs between the bounce filters and the screen pass, on
// targets it owns, and the screen pass reads its result afterwards. The chain's units are free at
// that point (no filter pass is in flight) and the result borrows the per-vertex vertex-light slot,
// which only a V sweep uses and a V sweep and the reservoir chain never run in the same mode. It
// It must not borrow VGI_RAW_UNIT, the per-vertex tracer's other slot, which a bind between the
// chain and the screen once turned into the wrong fetch.
#define RIS_AUX_UNIT AUX_UNIT   // this frame's half-res normal + view distance plane
#define RIS_SRC_UNIT VAR_UNIT   // the previous stage of the chain, sampled read-only
#define RIS_HIST_UNIT PRAUX_UNIT // last frame's reservoir, for the temporal merge
#define RIS_RES_UNIT VGI_UNIT   // the reservoir the screen pass reads
// Work list item 5: the TAA resolve runs after every world pass in the frame and each of these
// units is rebound by the pass that samples it before that pass draws, so it borrows existing
// slots instead of asking WebGL2 for a 17th unit. Unit 0 is left alone: the resolve's own draw
// binds its colour target there through raylib.
#define TAA_CUR_UNIT HALF_UNIT  // this frame's composite
#define TAA_DEPTH_UNIT AUX_UNIT // this frame's depth texture
#define TAA_HIST_UNIT PRAUX_UNIT // previous accumulated colour, a = view distance
#define TAA_LEN_UNIT NOISE_UNIT  // previous accumulated frame count
// Halton camera jitter positions. Eight steps of the (2,3) sequence cover the pixel with a
// low-discrepancy pattern; the history keeps averaging past it with the per-frame noise seeds.
#define TAA_JITTER_STEPS 8

// Lit program per pass, the value of LIT_MODE inside lit.fs.
// LIT_HALF_AUX is LIT_HALF plus a second fragment output: the a-trous filter's normal plane.
// LIT_HALF_AUX_FACE also writes the face id plane (work list item 2) through lit_face.vs.
enum LitPass { LIT_INLINE, LIT_HALF, LIT_HALF_AUX, LIT_COMPOSITE, LIT_HALF_AUX_FACE };

// Uniform locations of one lit program. Out of Gpu so the per-vertex GI state can hold one.
struct Lit {
    Shader sh;
    int view_loc, trace_mode_loc, tri_count_loc, bounce_loc, nrays_loc, stride_loc, full_loc, blue_loc;
    int frame_loc;          // u_frame, nonzero only while SVGF is accumulating
    int path_bounces_loc;   // -1 in the one-bounce programs, which compile the uniform out
    int vgi_loc, vgi_map_loc, vgi_base_loc;   // per-vertex GI light, corner map, chunk base
    int face_base_loc;                        // u_face_base: this chunk's first corner, for the face map
    int vgi_ready_loc;                        // 0 while the light texture is missing
    int light_grid_loc, light_data_loc;       // light grid cell indices and the light records
    int light_origin_loc, light_cell_loc, light_dim_loc;   // the grid's cell space
    int light_gain_loc, light_emit_loc;       // u_light_gain, u_light_emit: set every frame, they follow the arena's night fade
    int sun_tan_loc;                          // u_sun_tan: tan of the sun's angular radius, 0 = point sun
    int ray_max_loc;                          // u_ray_max: bounce ray distance cap, 0 = uncapped
    // The player's capsule, traced by every program that includes trace.fs (see trace.fs).
    int pill_a_loc, pill_b_loc, pill_col_loc;
    // The enemy's skeleton bones, traced the same way (see trace.fs).
    int bone_a_loc, bone_b_loc, bone_n_loc, bone_bound_loc, bone_col_loc;
};

// Per-vertex bounce light (work list item 1). The scene is static and the bounce is view
// independent, so the tracer runs once per scene: every frame traces one budget slice of welded
// mesh vertices until each vertex holds vgi_samples samples, then the sweep stops for good.
typedef struct VgiAccum {
    RenderTexture2D accum;  // RGBA16F, DATA_TEX_W wide: rgb radiance sum, a = samples taken
    Texture2D map;          // R32F, one texel per mesh corner: the welded vertex slot it joins
    Texture2D raw;          // R32F, one texel per welded slot: a mesh corner that owns it
    int slots;              // welded vertex count
    int rows;               // accum height, in DATA_TEX_W texels per row
    int pass;               // samples taken so far, also the elevation stratum of the next one
    int row;                // next row of the current pass
    int ready;              // 1 once every vertex holds every sample
    Shader trace;           // one bounce per slot, accumulated by blending (vgi_accum.fs)
    int pass_loc, row0_loc, rows_loc, count_loc, samples_loc, raw_loc, tri_count_loc, trace_mode_loc;
    int sky_loc;
    float baked_key[6];     // key direction and radiance the last pass traced against
} VgiAccum;

// Work list item 3: many small lights. One light per emissive face the generator emits, sampled by
// the shading pass as a point: lamp heads and windows are small, and one visibility ray is exact
// for a point, so no light is noisier than the others.
#define LIGHT_GRID_K 4          // lights per grid cell, unrolled in lit.fs
#define LIGHT_PROP_K 8          // work list item 9: lights per cell in the reservoir's proposal grid
#define LIGHT_TEX_W 4096        // texels per row of the light data texture (DATA_TEX_W)

typedef struct Light {
    Vector3 pos;
    Vector3 rgb;        // linear radiance * emitter area * the emitter's colour, so a big window reads brighter
} Light;

typedef struct LightGrid {
    Light *items;       // heap: grown by generate.c as it records emissive faces
    int count;          // lights recorded for this scene
    int cap;
    int lamps;          // lamp heads, for the HUD
    int windows;        // window panes, for the HUD
    Texture2D index;    // RGBA32F: one texel per cell, LIGHT_GRID_K indices into data, -1 = none
    Texture2D data;     // RGBA32F: two texels per light, (pos, 0) (intensity rgb, 0)
    // Work list item 9: the reservoir's proposal grid. The same town cells as the shading grid,
    // but the eight nearest lights to a cell instead of four, so a light past the fourth still has
    // a way into the estimate. Two RGBA32F texels a cell, four lanes each; the shading grid above
    // stays at four and is not touched.
    Texture2D prop;
    int w, h;           // index texture size, one texel per grid cell
    float origin_x;     // world xz of cell (0, 0)
    float origin_z;
    float cell;         // cell size, m
    int uniforms_dirty; // set by light_build so light_bind publishes the grid constants once
} LightGrid;

// An a-trous program and the uniform locations of its variant. face_loc is -1 in the plain one.
typedef struct AtrousFilter {
    Shader sh;
    int aux_loc, var_loc, face_loc, step_loc, sigma_n_loc, sigma_z_loc, sigma_l_loc, use_var_loc, sigma_v_loc;
} AtrousFilter;

// Work list item 9: reservoir-based sampling of the item-3 lights. One RGBA32F texel per bounce
// texel carries (light index, W, samples, view distance): the light the last stage chose, the
// weight that turns its shading into the full sum over the lights, how many candidates it stands
// for, and the surface distance the temporal test compares. Three passes build it at the bounce
// target's resolution: candidates, 3x3 spatial reuse, then temporal reuse through the previous
// frame's view-projection. The screen pass adds the winning light's contribution at full res with
// one shadow ray. Mode 0 draws the grid program, so this whole chain is dead while it is off.
typedef struct Ris {
    Shader gen;         // draw candidate lights per bounce texel (ris_gen.fs)
    Shader spatial;     // merge the 3x3 reservoirs (ris_spatial.fs)
    Shader temporal;    // merge last frame's reprojected reservoir (ris_temporal.fs)
    struct RisLoc {
        int aux, src, hist, data, prop, count, inv_vp, eye, prev_vp, prev_eye, has_hist, frame, m_max;
        int origin, cell, dim;               // the town cell space of the proposal grid
        int nodes, tris, trace_mode, tri_count;   // the candidate stage's shadow rays
        int pill_a, pill_b, pill_col;   // the player's capsule, traced by the candidate stage
    } loc[3];                   // one per stage: uniform locations are per-program
    RenderTexture2D gen_tex;
    RenderTexture2D spatial_tex;
    RenderTexture2D hist[2];    // previous frames, ping-pong: the pass never samples its own target
    Texture2D result;           // the stage this frame's screen pass samples
    int hist_index;
    int hist_valid;             // clear after a reset, so temporal reuse starts from this frame
    int frame;                  // per-frame seed; advances only while temporal reuse is on
    int ready;                  // 1 once the RIS screen programs exist
    int ran;                    // 1 while the screen programs must be the RIS variants
    Matrix prev_vp;             // previous frame's jittered view-projection, for the reprojection
    Vector3 prev_eye;
} Ris;

// Uniform locations of the temporal resolves (work list item 5 and its two successors on X).
// alpha/gamma/edge are only present in modes 2 and 3; GetShaderLocation returns -1 for a name a
// program does not declare, and SetShaderValue ignores -1.
typedef struct TaaLoc {
    int cur_loc, depth_loc, hist_loc, len_loc, inv_vp_loc, prev_vp_loc;
    int eye_loc, prev_eye_loc, has_history_loc, history_max_loc, depth_tol_loc;
    int alpha_loc, gamma_loc, edge_loc, ratio_loc;   // work list item 12: mode 2/3 tunables
} TaaLoc;

typedef struct Gpu {
    Model sky;              // cube, 900
    Shader sh_sky;
    int view_loc_sky;
    Shader sh_depth;        // world depth prepass: lit.vs with an empty fragment body
    Shader sh_depth_face;   // same prepass with lit_face.vs, so the face pass's EQUAL depth matches exactly
    int depth_face_base_loc;
    // The per-vertex GI pass needs its own prepass too. Its vertex shader fetches the material, and
    // one extra fetch is enough to move gl_Position by an ulp on Metal, which fails the EQUAL depth
    // test in horizontal stripes (work list item 2 found the same trap for the face pass).
    Shader sh_depth_vgi;
    int depth_vgi_base_loc;
    // The world: traced sun shadow, traced bounce, sky. One program per pass (LIT_INLINE,
    // LIT_HALF, LIT_HALF_AUX, LIT_COMPOSITE), each compiled with only its own path so the
    // half-res bounce does not carry the composite's registers and the composite does not
    // carry the trace loop's. LIT_HALF_AUX only exists for the a-trous denoiser's normal plane.
    struct Lit lit[4];
    // One-bounce programs above, multi-bounce path programs below. Keeping both compiled means the
    // P-off shaders are the exact ones from before, so their cost and image do not move.
    struct Lit lit_path[4];
    // Work list item 1: the inline pass with the per-vertex bounce instead of the per-pixel one.
    struct Lit lit_vgi;
    VgiAccum vgi;
    // Work list item 2: the half-res pass that also writes the face id plane, in one-bounce and
    // path forms. Only the face-aware filter selects them, so the other programs never see the
    // extra attribute or the third attachment.
    struct Lit lit_face;
    struct Lit lit_path_face;
    // Work list item 3: every world program above compiled a second time with the light grid
    // (LIT_LIGHTS). The sky and the key light are the cycle's in both sets.
    struct Lit lit_night[4];
    struct Lit lit_path_night[4];
    struct Lit lit_vgi_night;
    struct Lit lit_face_night;
    struct Lit lit_path_face_night;
    // Work list item 8: the screen passes with the reflection ray, one per pass the screen can be
    // drawn with (composite, inline, per-vertex inline) in day and dusk form. They are compiled on
    // the first M toggle, so a page that never asks for reflections never pays for them.
    struct Lit lit_refl;
    struct Lit lit_inline_refl;
    struct Lit lit_vgi_refl;
    struct Lit lit_refl_night;
    struct Lit lit_inline_refl_night;
    struct Lit lit_vgi_refl_night;
    Texture2D mat_map;      // RGBA8, one texel per mesh corner: its flat face's FaceMaterial
    Texture2D minimap;      // RGBA8 MINIMAP_SIZE square: scene 5's terrain from above, built once per scene load; id 0 elsewhere
    int refl_ready;         // 1 once the six programs above exist
    unsigned int sky_ubo;   // the Sky uniform block (SkyBlock), bound at binding point 0
    LightGrid light_grid;
    // Work list item 9: the RIS reservoir chain and the two dusk screen programs it feeds. The
    // programs compile on the first Y press that asks for a sampling mode, so a page that never
    // does keeps its exact startup compile and its exact grid image.
    Ris ris;
    struct Lit lit_ris;         // composite pass reading the reservoir
    struct Lit lit_refl_ris;    // the same with the work list item 8 mirror ray
    Texture2D face_map;     // R32F, one texel per mesh corner: its flat face id (work list item 2)
    Texture2D blue;         // R8 BLUE_NOISE_SIZE square, built by noise.c
    Texture2D blue2;        // RGBA8: two 16-bit rank maps packed low byte / high byte, for the 2D jitter
    RenderTexture2D half;   // RGBA16F: rgb bounce light, a = view distance for the edge-aware upsample
    Texture2D half_aux;     // RGBA16F second attachment of half: rgb normal, a view distance (0 = no geometry)
    Texture2D half_face;    // R32F third attachment of half: the flat face id, exact below 2^24
    int half_face_attached; // 1 while the face plane is attached to the half framebuffer
    RenderTexture2D half_tmp; // a-trous / blur scratch, never the filter destination back into half
    RenderTexture2D half_alt; // second a-trous scratch, so no pass samples its own target
    Shader sh_blur;
    int blur_dir_loc;
    int blur_radius_loc;
    AtrousFilter atrous;      // plain a-trous: the exact program of the other filter modes
    AtrousFilter atrous_face; // same source with ATROUS_FACE: rejects taps on another flat face
    // SVGF: temporal pass plus the variance-guided a-trous variant. The history and its
    // luminance moments ping-pong, so the pass that writes a frame never samples it.
    Shader sh_temporal;
    struct TemporalLoc {
        int cur_loc, aux_loc, prev_aux_loc, hist_loc, moments_loc;
        int inv_vp_loc, prev_vp_loc, eye_loc, prev_eye_loc;
        int has_history_loc, alpha_loc, hist_max_loc, reject_loc, reset_loc, moment_loc, var_floor_loc, depth_loc, normal_loc;
        } temporal;
    RenderTexture2D hist[2];   // rgb accumulated bounce, a = view distance; attachment 1 = moments
    Texture2D moments[2];      // RGBA32F: mean luma, mean square, variance, history length
    RenderTexture2D aux_prev;  // previous frame normal plane, copied after each temporal pass
    int hist_index;            // slot holding the latest accumulated frame
    int hist_valid;            // clear after a reset, so the next pass starts from the current sample
    int svgf_frame;            // frame counter added to the sample seed only while svgf is active
    Matrix prev_vp;            // previous frame view-projection, for reprojection
    Vector3 prev_eye;
    Shader sh_copy;
    // Work list item 5: full-frame TAA. taa_cur is the frame the world pass renders into while the
    // toggle is on; its depth is a texture, so the resolve can unproject each pixel instead of
    // carrying a distance plane through every world program. Two history slots ping-pong: colour
    // with the view distance in alpha, and the accumulated frame count in a second attachment.
    RenderTexture2D taa_cur;   // RGBA16F colour + sampleable depth texture, full res
    RenderTexture2D taa_hist[2];
    Texture2D taa_len[2];      // R32F attachment 1 of each history slot: accumulated frame count
    int taa_index;             // history slot holding the latest resolved frame
    int taa_valid;             // clear after a reset, so the next resolve starts from the current sample
    int taa_frame;             // steps the Halton jitter and, through u_frame, every per-pixel noise seed
    Matrix taa_prev_vp;        // previous frame's jittered view-projection
    Vector3 taa_prev_eye;
    Shader sh_taa;             // resolve: reproject, clamp to the current 3x3, blend
    Shader sh_taa_blit;        // resolved frame to the screen, alpha forced opaque
    // Work list item 12: X mode 2's resolve (variance clip + Catmull-Rom history) and mode 3's
    // (MSAA frame, geometry edges taken from the current frame). Compiled on the first press that
    // selects the mode, so a page that never leaves mode 0 or 1 keeps work list item 5's startup.
    Shader sh_taa2;
    Shader sh_taa_msaa;
    TaaLoc taa2;
    TaaLoc taa_msaa;
    unsigned int msaa_fbo;     // X mode 3: 4x MSAA colour + depth renderbuffers, resolved into taa_cur
    unsigned int msaa_color;
    unsigned int msaa_depth;
    int msaa_w, msaa_h;
    TaaLoc taa;
    Mesh celery;               // the enemy body, re-skinned on the CPU and re-uploaded per enemy per frame
} Gpu;

// Axis-aligned box standing on the ground: center.y == size.y / 2.
// The center is also the draw position.
typedef struct Building {
    Vector3 center;
    Vector3 size;           // full width (x), height (y), depth (z)
    Color color;
} Building;

// Collision solids, separate from the render triangles. The capsule test is cheap and
// runs a few times a tick, so a few hundred boxes cost nothing next to the raster.
#define MAX_COLLIDERS 512

typedef struct Buildings {
    Building items[MAX_COLLIDERS];
    int count;
    float player_radius;    // sphere around the eye; keeps the 0.1 near plane out of walls
} Buildings;

// One convex collision solid: a closed vertex hull whose faces are convex polygon loops, in the
// outward CCW order of the render quads. The capsule test sees the whole solid, so a face split into
// render triangles never leaves an internal edge to catch on. Every shape builder emits one.
#define CONV_MAX_VERTS 16
#define CONV_MAX_FACES 12
#define CONV_MAX_FACE_VERTS 8

typedef struct ConvFace {
    unsigned char first, count;   // corners in Convex.idx
} ConvFace;

typedef struct Convex {
    Vector3 v[CONV_MAX_VERTS];
    unsigned char idx[CONV_MAX_FACES * CONV_MAX_FACE_VERTS];
    ConvFace face[CONV_MAX_FACES];
    Vector3 n[CONV_MAX_FACES];   // face plane normal, outward
    float d[CONV_MAX_FACES];     // face plane offset: dot(n, v) for any corner
    Vector3 lo, hi;              // world AABB, the grid's broadphase
    unsigned char nv, nf;
} Convex;

// Collision solids are convex, so a ramp is a real slope. A uniform grid in XZ keeps one capsule
// query to the few cells its radius touches: cell[] holds the first item of each cell, cell[ncells]
// the end, and items[] indexes World.solids. A solid spanning several cells is listed in each of them.
typedef struct CollGrid {
    int *cell;              // heap, ncells + 1 offsets into items
    int *items;             // heap, convex solid indices bucketed by cell
    int ncells;
    int ncx, ncz;           // cells across x and z
    float x0, z0;           // outer corner of cell (0, 0)
    float cell_size;        // m
    int cap;                // items allocated
} CollGrid;

// One render triangle; the colour is the flat albedo of the face. face is the id of the flat
// polygon it belongs to: both triangles of a quad carry the same id, and a crease gets two.
typedef struct Tri {
    Vector3 a, b, c;
    Color col;
    int face;
} Tri;

// A heightfield: the corner heights of an n x n grid of cells, x/z fixed by the origin and the cell
// size. Scene 5's ground is one; the generator fills it with the plane it draws, and collision.c
// samples the same two triangles per cell, so the body stands on the surface that is rendered.
typedef struct Terrain {
    float *h;               // heap, (n + 1)^2 heights: h[iz * (n + 1) + ix]
    int n;                  // cells across; 0 when the scene has no heightfield
    float x0, z0;           // world x/z of height (0, 0)
    float cell;             // m per cell
    unsigned char *biome;   // heap, bn x bn region mask (enum Biome): biome[j * bn + i], north row first
    int bn;                 // mask texels across the same extent as the heights; 0 = none
} Terrain;

#define MAX_TRIANGLES 60000
// raylib indices are 16-bit: one Model holds at most 65535 vertices, 21845 triangles.
// 16384 keeps a margin and bounds the upload buffer.
#define MESH_CHUNK_TRIS 16384

typedef struct World {
    Tri *tris;              // heap, MAX_TRIANGLES entries, filled once by generate.c
    Terrain terrain;        // scene 5's heightfield; n = 0 for every other scene
    int tri_count;
    int face_count;         // flat faces: a quad counts once here, its two triangles in tri_count
    FaceMaterial *face_mat; // heap, one per flat face
    Convex *solids;         // heap, one convex collision solid per generated shape
    int solid_count;
    int solid_cap;
    Model models[(MAX_TRIANGLES + MESH_CHUNK_TRIS - 1) / MESH_CHUNK_TRIS];
    int model_count;
} World;

// One node is exactly two RGBA32F texels, so the array uploads as is.
// Leaf: count > 0, left_or_first = first entry of Bvh.order. Inner: count == 0, children at
// left_or_first and left_or_first + 1. Indices stay below 2^24, so float holds them exactly.
typedef struct BvhNode {
    Vector3 lo;
    float left_or_first;
    Vector3 hi;
    float count;
} BvhNode;

// Traversal stack depth in trace.fs; the builder makes a leaf at this depth whatever its size.
// [chosen] The per-thread stack size sets GPU occupancy: 26 held the depth-25 tree of the old 120k-tri town and beat 32 by 1.2 ms; 20 gave nothing more.
#define BVH_MAX_DEPTH 26
// [chosen] A/B on the old 120k-tri town: 2-tri leaves beat 4 by 3.3 ms; 1 gained under 1 ms and pushed the build to 128 ms.
#define BVH_LEAF_TRIS 2
// [chosen] 32 bins beat 12 by 1.6 ms; 64 was slower and cost 40 ms more build.
#define BVH_BINS 32
// [chosen] SAH cost of one node visit in units of one triangle test; 1.0 measured as noise, 0 splits whenever area-weighted counts drop.
#define BVH_SAH_TRAVERSE 0.0f
// Texels per row of the node and triangle textures; WebGL2 guarantees at least 2048, Apple GPUs 16384.
#define DATA_TEX_W 4096
// Rows bvh_upload adds after the world's in each texture for the player's body, which
// player_rig.c rewrites per frame: a header entry plus up to 2047 node entries, and 1365 triangles.
// trace.fs finds the node rows from the texture's height and carries the same count.
#define BODY_NODE_ROWS 2
#define BODY_TRI_ROWS 1
// Texture units; raylib's model draw binds only unit 0.
#define NODE_UNIT 1
#define TRI_UNIT 2

typedef struct Bvh {
    BvhNode *nodes;         // heap, allocated once for 2 * MAX_TRIANGLES nodes
    int node_count;
    int *order;             // heap, allocated once for MAX_TRIANGLES: triangle indices in leaf order
    int depth;              // deepest leaf
    float build_ms;         // CPU time of bvh_build
    Texture2D node_tex;     // RGBA32F, 4 texels per inner node: both child boxes (bvh_upload)
    Texture2D tri_tex;      // RGBA32F, 3 texels per triangle in leaf order: v0, v1 - v0, v2 - v0
} Bvh;



typedef struct Trace {
    enum TraceMode mode;    // T cycles BVH, brute force, off
    int preset;             // index into DEFAULT_SCENE_PRESETS
} Trace;

// Test jump pad, flat on the ground, not solid. Deadlock documents no launch speed, so the
// launch velocity is [chosen]: solved at startup so the arc peaks at `apex` and lands on `target`.
typedef struct JumpPad {
    Vector3 center;         // y = 0
    float radius;
    Vector3 target;         // landing point, feet height (a roof top)
    float apex;             // peak feet height
    Vector3 launch;         // m/s, filled by init_movement
} JumpPad;

typedef struct JumpPads {
    JumpPad items[4];
    int count;
    int lock;               // launched; cleared once the feet leave every pad
} JumpPads;

// Profiler state. The ring holds ~4 s at 120 fps: enough frames for a stable 1% low.
#define PERF_FRAMES 512
typedef struct Perf {
    float ms[PERF_FRAMES];  // wall-clock interval between frames
    float gpu[PERF_FRAMES]; // GPU time of a recent frame, -1 if none resolved that frame
    int next;               // slot the next frame writes
    int count;              // filled slots
    int gpu_ok;             // timer query extension present
    int vsync_off;          // page opened with ?novsync: main loop on setTimeout(0), frame time ~ cost
    double shown_at;        // s, last readout update
    float fps, avg_ms, worst_ms, low1_fps, gpu_avg_ms;   // readout, over the last second
} Perf;

typedef struct Scene {
    Player player;
    FrameInput input;
    SourceMouse mouse;
    View view;
    MoveParams params;
    MoveState move;
    Dash dash;
    Air air;
    Slide slide;
    Knife knife;
    Enemies enemies;
    Mantle mantle;
    Buildings buildings;
    CollGrid coll;          // triangle collision grid, built from world.tris on scene load
    JumpPads pads;
    SceneSpec spec;
    World world;
    Bvh bvh;
    Trace trace;
    Lighting light;
    Sky sky;                // day-night cycle state, from DEFAULT_SKY
    Perf perf;
    Gpu gpu;
} Scene;

#endif // SCENE_H
