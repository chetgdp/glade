// game.h
// the master header: includes scene.h and default.h, declares g and cross-file prototypes.
#ifndef GAME_H
#define GAME_H

#include "scene.h"
#include "default.h"

// THE piece of data that we are operating on
extern Scene g;

// init.c
void InitGame(void);

// update.c
void sample_input(Scene *s);
void update_fov(Scene *s);
void move_tick(Scene *s, enum KEYBINDS down, enum KEYBINDS pressed);
void enemies_spawn(Scene *s);
Vector3 eye_of(const Player *p);
Vector3 look_dir(float yaw, float pitch);
void source_mouse_delta(SourceMouse *m, float inmousex, float inmousey, float *out_x, float *out_y);
void source_mouse_scale(SourceMouse *m, float *x, float *y);
void source_mouse_apply(SourceMouse *m, float *yaw_deg, float *pitch_deg, float mouse_x, float mouse_y);
float scale_fov_by_width_ratio(float fovDegrees, float ratio);

// celery.c: the enemy body
void celery_pose(float t, Vector3 feet, Vector3 face, CeleryPose *out);
void celery_skin(const CeleryPose *p, float *pos);   // CELERY_NV world positions, xyz packed
float celery_hit(const CeleryPose *p, Vector3 a, Vector3 b, int *crit);   // entry fraction, 2 = miss
int celery_vertex_count(void);
int celery_bone_parent(int j);   // -1 for the root
const unsigned short *celery_indices(int *count);

// collision.c
void collide_build(Scene *s);   // bucket world.tris into the collision grid after generate_world
float capsule_box(Vector3 feet, float eye_h, float r, const Building *b, Vector3 *n);
void resolve_body(const Scene *s, Vector3 *feet, float eye_h, Vector3 *vel, int *ground);
int move_body(Scene *s, Vector3 delta);
int ground_probe(Scene *s, Vector3 *gn);
float wall_probe(const Scene *s, float reach, Vector3 *n);
float segment_hit(const Scene *s, Vector3 a, Vector3 b);   // first entry into a solid along a->b, above 1 for none
int body_free(const Scene *s, Vector3 feet, float eye_h);
int terrain_height(const Scene *s, float x, float z, float *h, Vector3 *n);  // scene 5's heightfield; 0 = none

// generate.c: fills s->world.tris (allocated on first call, reused after) and s->buildings from s->spec.
void generate_world(Scene *s);

// bvh.c
void bvh_build(Bvh *b, const Tri *tris, int n);  // allocates on first call; sets nodes, order, depth, build_ms
void bvh_upload(Bvh *b, const Tri *tris, int n); // (re)creates node_tex and tri_tex; unloads old ones

// vgi.c
void vgi_build(Scene *s);      // weld the corners, (re)create the vertex light and its maps
void vgi_reset(Scene *s);      // drop the accumulated light, restarting the sweep
void vgi_frame(Scene *s);      // trace one budget slice of vertices; nothing once every vertex is done
void vgi_bind(Scene *s);       // bind the vertex light and the corner map for the world pass
void vgi_draw_world(Scene *s); // world draw with the per-vertex light interpolated in the vertex shader
void vgi_draw_depth(Scene *s); // depth prepass from the same vertex shader, so EQUAL depth matches

// light.c: work list item 3, the many-lights grid the generator's emissive faces feed.
void light_build(Scene *s);   // lay out the cell grid and upload the light textures
void light_bind(Scene *s);    // publish the grid constants once, hand both textures to their units

// ris.c: work list item 9, the many-light reservoir chain behind the L toggle's lights.
int ris_init_programs(Scene *s);   // compile the three reservoir passes on first use
void ris_reset(Scene *s);          // drop the temporal reservoir after a toggle, scene change or resize
void ris_frame(Scene *s, Matrix vp, Vector3 eye);  // build this frame's reservoir, bind it for the screen
void init_ris_programs(Scene *s);  // compile the two RIS screen programs on first use


// draw.c
RenderTexture2D load_color_target(int w, int h, int fmt);  // colour-only FBO, no depth
// sky.c: the day-night cycle (DEFAULT_SKY).
void sky_compute(const SkySpec *k, float hour, float time, SkyBlock *b, float *el_out);  // one hour's light set
void sky_frame(Scene *s, float dt, int scrub_dir);  // advance the hour, refill s->sky.block
void sky_upload(Scene *s);         // draw.c: the block into the Sky uniform buffer

void draw_hud(const Scene *s);
void init_shaders(Scene *s);
void init_world_meshes(Scene *s);  // unloads any previous world models first
void bind_trace_data(Scene *s);    // per frame: node/tri textures to their units, mode and count uniforms
void draw_world(Scene *s, Camera3D cam, enum LitPass pass);
void svgf_reset(Scene *s);         // drop accumulated history after a setting or scene change
void temporal_accumulate(Scene *s, Matrix vp, Vector3 eye);  // reproject + blend one SVGF frame
void ensure_taa_targets(Scene *s); // full-res frame target + two history slots, following the window
void taa_reset(Scene *s);          // drop the TAA history after a toggle, scene change or resize
void taa_jitter_projection(Scene *s);  // offset this frame's projection by a Halton sample
void taa_resolve(Scene *s, Matrix vp, Vector3 eye);  // reproject + clamp + blend one TAA frame
void taa_blit(Scene *s);           // resolved frame to the screen, before the HUD
// work list item 12: X modes 2 and 3
void init_taa_mode_programs(Scene *s, int mode);  // compile a new resolve on the first press that selects it
void taa_resolve2(Scene *s, Matrix vp, Vector3 eye);     // variance clip in YCoCg + Catmull-Rom history
void taa_resolve_msaa(Scene *s, Matrix vp, Vector3 eye); // MSAA frame, geometry edges stay current
int ensure_msaa_target(Scene *s);  // 4x MSAA colour + depth renderbuffers; 0 = the driver refused
void taa_msaa_resolve(Scene *s);   // blit colour and depth from the MSAA target into taa_cur
void init_reflect_programs(Scene *s);  // work list item 8: compile the mirror screen passes on first use
int reflections_on(const Scene *s);    // 1 while the M toggle can actually draw a mirror ray

// noise.c
void blue_noise_build(unsigned char *out8, unsigned char *out_rgba);  // legacy byte map + two packed 16-bit rank maps

// main.c
float lights_level(const Scene *s);  // 0..1: the arena's night fade (with its L override), else the L toggle
int lights_on(const Scene *s);       // the light-grid programs draw this frame
void load_scene_preset(Scene *s, int preset);  // generate, build, upload, mesh, respawn

// player_rig.c: the player's skinned body: drawn, and traced by shadow rays. No movement or collision.
void player_rig_init(void);
void player_rig_reset(void);  // after bvh_upload: the body's rows in the new textures are empty
enum { RIG_HIDDEN, RIG_LIVE, RIG_CLIP, RIG_TPOSE };
// What RIG_LIVE reads of the movement: vf, vr = the velocity along the view's yaw and to its right, m/s;
// crouch = the game's crouch state (not the slide); slide = the game's ground slide; dash, adash = how
// far through a ground dash or an air dash the game is, 0 (none) to 1; djump = the dash jump's lift-off
// speed, m/s, for the airtime a dash jump started, else 0; ddash = the down dash's speed, m/s, off
// the ground in an airtime that had a down dash, else 0; ajump = the air jumps used in this
// airtime, 0 on the ground; wjump = the wall jumps used in this airtime, 0 on the ground; wall =
// rad from the view's yaw to the wall of the last wall jump or wall hold, or to the ledge of a mantle (the wall's own launch
// speed is the jump's: wall_launch_speed and jump_speed are both 295 HU); whold = the game's wall
// hold timer, s, off the ground (it grows on every tick the hold acts), else 0; mantle = how far
// through a mantle the game is, 0 (none) to 1.
// knife = what the right arm does with the knife (the knife layer, over any movement state); knife_u =
// SWIPE: 0 to 1 through the swipe, STAB: 0 to 1 how far out the thrust is, THROWN: s since the release;
// grip = where the game has the knife's base, world, in every mode that holds it (CATCH: where it will land);
// knife_held = the knife is in the hand (not thrown, stuck or flying back).
enum { RIG_KNIFE_NONE, RIG_KNIFE_GUARD, RIG_KNIFE_SWIPE, RIG_KNIFE_STAB, RIG_KNIFE_AIM, RIG_KNIFE_THROWN, RIG_KNIFE_CATCH };
typedef struct RigMove { int grounded; float vy, jump_speed, vf, vr; int crouch, slide; float dash, adash, djump, ddash; int ajump, wjump; float wall, whold, mantle; int knife; float knife_u; Vector3 grip; int knife_held; } RigMove;
#define KNIFE_LEN 0.25f   // m from the knife's base to its tip
#define KNIFE_W 0.07f     // m from the base's centre to each of its three corners
// Once per frame while the body shows, before anything traces: poses the joints and, with trace
// set and the pose changed, writes the skinned triangles and their boxes into the body's rows of
// the world's node and triangle textures. mode: RIG_LIVE follows mv (walk, jump, flight, landing),
// RIG_CLIP plays the test clip, RIG_TPOSE holds the T-pose. t in seconds.
void player_rig_pose(const Bvh *world, int trace, Vector3 feet, float yaw, int mode, float t, const RigMove *mv);
void player_rig_untrace(const Bvh *world);  // clears the body's rows, so the capsule casts the shadow
// The knife fixed to the right hand joint of the last pose, world: v = its tip, then the base's
// three corners. 0 while the hand does not hold it. The traced body carries the same four faces.
int player_rig_knife(Vector3 v[4]);
int player_rig_hand(Vector3 *p);  // 1 and the right hand joint of the last pose, world
void player_rig_draw(const float light[3]);  // the pose of the last player_rig_pose

// knife.c: the kunai, drawn with its own PBR shader
void knife_init(void);
// tip, direction d (unit), width axis r, thickness axis u, all world; eye = the camera
void knife_draw(const Scene *s, Vector3 eye, Vector3 tip, Vector3 d, Vector3 r, Vector3 u);

// perf.c
void perf_init(Perf *p);
void perf_frame(Perf *p);
void perf_begin_gpu(void);
void perf_end_gpu(void);
void perf_draw(const Perf *p);

#endif // GAME_H
