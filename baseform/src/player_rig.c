// player_rig.c
// The player's body: the SOMA xlo mesh on the 77 joints of SOMASkeleton77, skinned on the GPU.
// The pose is the T-pose (identity local rotations), a baked Kimodo clip, or what a small state
// machine picks from the movement state (see live_pose). Movement and collision do not read it.
// Shadow rays do: the same pose is skinned on the CPU into a small tree that trace.fs walks (see
// player_rig_pose).
#include "game.h"
#include "rlgl.h"
#include <GLES3/gl3.h>
#include "soma77_data.h"
#include "kunai.h"
#include <assert.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

static const char skin_vs[] = {
#embed "skin.vs"
, 0 };
static const char skin_fs[] = {
#embed "skin.fs"
, 0 };

#define RIG_MESH_NT (SOMA77_NI / 3)
// The traced body: the mesh, then the four faces of the knife in the right hand.
#define RIG_NT (RIG_MESH_NT + 4)
// The body's rows: a triangle is 3 texels and may start up to 2 texels into its row; the nodes
// are one header entry plus at most RIG_NT - 1 inner entries of 4 texels.
_Static_assert(3 * RIG_NT + 2 <= BODY_TRI_ROWS * DATA_TEX_W, "body triangles must fit their rows");
_Static_assert(4 * RIG_NT <= BODY_NODE_ROWS * DATA_TEX_W, "body nodes must fit their rows");
// The knife in the right hand, in the hand joint's own axes: -x runs along the fingers, +z is the
// thumb's side, -y the palm's.
#define KNIFE_GRIP_X (-0.075f) // [chosen] m: the knife's base, in the palm under the knuckles
#define KNIFE_GRIP_Y (-0.025f) // [chosen] m: and on the palm's side of the joints
#define KNIFE_TILT 1.22f       // [chosen] rad (70 degrees) the blade leans from the thumb's side toward the fingers
static const unsigned char knife_face[4][3] = { { 0, 1, 2 }, { 0, 2, 3 }, { 0, 3, 1 }, { 1, 3, 2 } };
// The knife's four corners (the tip, then the base's three) from the hand joint's matrix m: the
// base sits in the palm, the blade leaves the fist on the thumb's side, the base's first corner
// is on the back of the hand.
static void knife_place(const float m[12], float v[4][3]) {
  float c = cosf(KNIFE_TILT), s = sinf(KNIFE_TILT), h = 0.866f * KNIFE_W;
  // The blade's direction is (-s, 0, c); across it in the palm's plane is (c, 0, s).
  const float l[4][3] = { { KNIFE_GRIP_X - s * KNIFE_LEN, KNIFE_GRIP_Y, c * KNIFE_LEN },
                          { KNIFE_GRIP_X, KNIFE_GRIP_Y + KNIFE_W, 0.0f },
                          { KNIFE_GRIP_X + c * h, KNIFE_GRIP_Y - 0.5f * KNIFE_W, s * h },
                          { KNIFE_GRIP_X - c * h, KNIFE_GRIP_Y - 0.5f * KNIFE_W, -s * h } };
  for (int i = 0; i < 4; i++)
    for (int r = 0; r < 3; r++) v[i][r] = m[4 * r] * l[i][0] + m[4 * r + 1] * l[i][1] + m[4 * r + 2] * l[i][2] + m[4 * r + 3];
}

// Local rotations (x, y, z, w) of the 77 joints and the root's position in the model.
typedef struct { float q[SOMA77_NJ][4]; float root[3]; } Pose;
#define VIEW_ARM 27        // joints of one arm from the upper arm on: 3 of the arm, 4 of the thumb, 5 of each finger
#define VIEW_LEFT_ARM 12   // the left upper arm joint; the right one is SOMA77_RIGHT_SHOULDER + 1
_Static_assert(SOMA77_RIGHT_SHOULDER + 1 + VIEW_ARM == 67, "the right arm's joints end where the legs start");
// A first-person arm's target, in the right arm's model axes (x to the body's left; a left arm's is mirrored
// into them), from the eye: the grip point a in the palm, the hand's rotation hq, the knife's angle in the
// palm in degrees, and its key's scalars (see VKey).
typedef struct { float a[3], hq[4], ang, ax, curl, lunge, flip, shift, swv, spread, side, roll, drop, pose, digit[5][4]; } VArm;
// The view model's knife in the hand's axes: the middle of the grip, then the unit axes to the tip,
// across the width and across the thickness. Sizes are the mesh's (kunai.h) times VIEW_KNIFE_SCALE.
typedef struct { float o[3], d[3], r[3], u[3]; } VKnife;
#define VIEW_CHARGE_AFTER 0.1f // [chosen] s the attack is held before the first-person arms raise for the stab: a tap is a swipe

enum { ST_GROUND, ST_WALK, ST_UPHILL, ST_CROUCH, ST_CROUCH_MOVE, ST_SLIDE, ST_GDASH, ST_AIR, ST_LAND, ST_DDASH, ST_FALL, ST_AJUMP, ST_WJUMP, ST_WHOLD, ST_MANTLE, ST_ADASH, ST_DJUMP, ST_BHOP };
#define BLEND_TIME 0.1f   // [chosen] s: a change of state cross-fades from the pose shown at that moment
#define AIR_GRACE 0.08f   // [chosen] s off the ground without a jump before the flight pose, so a step or a seam does not start it
#define WALK_START 0.5f   // [chosen] m/s: ground speed that starts the walk cycle
#define WALK_STOP 0.3f    // [chosen] m/s: and the lower speed that ends it, so it does not flicker around one value
#define FACE_RATE 14.0f   // [chosen] 1/s: how fast the body turns toward the direction it moves in
#define UPHILL_ON 0.70f   // [from update.c] rise over run of the motion where the game's uphill slow-down starts (tan 35 degrees)
#define RISE_RATE 10.0f   // [chosen] 1/s: smoothing of the feet's rise and run; the ground flag and vel.y flicker tick by tick on a climb
#define RISE_MAX 20.0f    // [chosen] m/s: a larger step in height is a respawn or a scene change, not a climb
#define UPHILL_OFF 0.58f  // [chosen] tan 30 degrees: and the lower one that ends the climb cycle
#define UPHILL_SLOW 1.9f  // [chosen] m/s: the climb cycle starts under it; there it steps as fast as the walk cycle does at full speed (2.6 1/s)
#define UPHILL_FAST 2.3f  // [chosen] m/s: and ends over it, back to the walk cycle
#define SLIDE_GRACE 0.04f // [chosen] s (5 ticks) the slide pose outlasts the game's flag: a tick in the air clears the flag, and the tick that lands sets it again
#define HOLD_GRACE 0.04f  // [chosen] s the wall hold pose outlasts the game's hold timer standing still: the timer moves once per tick, a frame can fall between two ticks
#define FALL_OVER 1.25f   // [chosen] times the lift-off speed, downward: past it a jump's airtime is a fall (a jump onto level ground lands at 1.0; 1.25 is 0.86 m further down)
#define LAND_FULL 2.0f    // [chosen] times jump_speed: the impact speed that plays the landing clip's squat at its full depth (a fall of 4 jump heights, 6 m)
#define LAND_MIN 0.15f    // [chosen] the least share of the squat a landing shows (a step down)
#define LAND_QUICK 0.4f   // [chosen] the share of the squat under which a landing does not get shorter: the clip never plays faster than 2.5 times
#define BHOP_GAP 0.05f    // [chosen] s on the ground at most between a touchdown and the next jump for that jump to be a hop of a chain (the game jumps on the first tick after the landing; a frame may show that tick)
#define BHOP_AIR 0.2f     // [chosen] s the airtime before a hop lasted at least: the single ticks off the ground on a slope are not landings
#define KNIFE_FADE 0.06f  // [chosen] s: a change of the knife arm's mode cross-fades from the arm shown at that moment (a swipe lasts 0.12 s)
#define KNIFE_PALM 0.08f  // [chosen] m from the wrist joint, along the forearm, to the knife's base in the fist
#define KNIFE_REACH 0.98f // [chosen] share of the straight arm the knife arm stretches to at most, so the elbow keeps a side to bend to
#define BHOP_SPEED 2.0f   // [chosen] m/s over the ground a hop needs: the clip is a leap forward; under it the jump clip stays

static struct {
  Pose cur, from;                // the pose shown, and the one the current cross-fade started from
  int mode;                      // the mode of the last player_rig_pose
  int state;
  float state_t, blend;          // s in the state; s since the cross-fade started
  float air_t;                   // s off the ground
  float gnd_t, flight;           // s on the ground since the last touchdown; s the airtime before it lasted
  int side;                      // which half of the hop clip the last hop showed: the leading leg changes with every hop
  float slide_t;                 // s since the game last slid
  float last_t, last_vy;
  int ddash;                     // the game had a down dash in this airtime at the last call: the plunge starts once, when that turns on
  int ajump;                     // the air jumps the game had used at the last call: the tuck starts when the count goes up
  int wjump;                     // the wall jumps the game had used at the last call: the push-off starts when the count goes up
  float whold, hold_t;           // the game's wall hold timer at the last call; s since it last grew
  float phase;                   // 0..1 through the walk cycle
  float land, land_low;          // the share of the landing clip's squat this landing shows, from its impact speed; the lowest foot joint of land_up
  Pose land_up;                  // the landing clip's last frame, standing: what a landing's squat is scaled from
  float rise, run, last_y;       // m/s the feet climb and cover on the ground, smoothed alike; their height at the last call
  float face;                    // rad the body is turned from the view's yaw, toward its motion
  int back;                      // moving backward: the cycle runs in reverse and the body faces away from the motion
  int kn;                        // the knife arm's mode at the last call, -1 before the first
  float kn_blend;                // s since that mode started
  float kn_q[4][4], kn_from[4][4]; // the right arm's four local rotations as shown, and as they were when the mode started
  float hand[12];                // the right hand joint of the last pose, to the world
  int knife_on, knife_sent;      // the hand holds the knife in the last pose; in the pose the textures hold
  float knife[4][3];             // the knife in that hand, world: the tip, then the base's three corners
  float view_t;                  // the first-person arms: t of the last call
  int view_mode; float view_u;   // the game's knife mode and its clock at the last call
  int view_clip; float view_ct;  // the clip playing, -1 before the first call; s into it
  float view_blend, view_fade;   // s since that clip started; s its cross-fade takes
  int view_chain; float view_chain_t; // the swipe's place in its chain; s since it started
  int view_dbg; float view_dbg_t;     // a clip and its time held for inspection, -1 none
  VArm view_cur[2], view_from[2]; // the two arms' targets as shown (right, left), and as they were when the clip started
  int view_hid[2];               // the arms were out of the frame when the clip started (right, left)
  float view_lq[2][VIEW_ARM][4]; // the two arms' local rotations of the last player_rig_view (left, right)
  VKnife view_kn; int view_grip; // the knife in the right hand's axes; the fingers closed on it
  int view_held;                 // the hand had the knife at the last call
  float view_turn[2];            // degrees the wrist's range turned the hand back from its key at the last call (right, left)
  int view_hide[2];              // the arms were not drawn at the last call (right, left)
  int view_rel_on; float view_rel_t; // a release in first person: 2 on its frame, 1 after; t of that frame
  Vector3 view_rel[4], view_rel_off; // the knife in the hand on that frame (as v of player_rig_view); from the game's tip to it
  Matrix view_squash;            // the view model's field of view, as the model matrix of its draw
  float view_bone[SOMA77_NJ][12];
  Mesh mesh;
  Material mat;
  int bone_loc, exposure_loc, sky_loc;
  float bone[SOMA77_NJ][12];     // this frame's bind-to-world joint matrices
  // The traced copy. The tree is built once over the bind pose and keeps its shape; each frame
  // only refits the boxes, which holds up because triangles that are neighbours on the skin stay
  // neighbours in every pose.
  Bvh bvh;
  BvhNode nodes[2 * RIG_NT];
  int order[RIG_NT];
  short gid[2 * RIG_NT];         // inner node -> its entry in the texture, as in bvh_upload
  int inner;
  int traced;                    // what the textures hold: -1 unknown, 0 no body, 1 the pose in sent
  float sent[SOMA77_NJ][12];
  float tri_buf[BODY_TRI_ROWS * DATA_TEX_W * 4];
  float node_buf[BODY_NODE_ROWS * DATA_TEX_W * 4];
} rig = { .traced = -1, .mode = -1, .kn = -1, .view_mode = -1, .view_clip = -1, .view_dbg = -1 };

// 3x4 row-major affine: rows of [R | t].
static void mul34(const float a[12], const float b[12], float o[12]) {
  for (int r = 0; r < 3; r++) {
    for (int c = 0; c < 3; c++) o[r * 4 + c] = a[r * 4] * b[c] + a[r * 4 + 1] * b[4 + c] + a[r * 4 + 2] * b[8 + c];
    o[r * 4 + 3] = a[r * 4] * b[3] + a[r * 4 + 1] * b[7] + a[r * 4 + 2] * b[11] + a[r * 4 + 3];
  }
}

// Local joint transform from a unit quaternion and a translation.
static void local34(const float q[4], const float t[3], float o[12]) {
  float x = q[0], y = q[1], z = q[2], w = q[3];
  const float s = 2.0f;
  o[0] = 1.0f - s * (y * y + z * z); o[1] = s * (x * y - z * w); o[2] = s * (x * z + y * w); o[3] = t[0];
  o[4] = s * (x * y + z * w); o[5] = 1.0f - s * (x * x + z * z); o[6] = s * (y * z - x * w); o[7] = t[1];
  o[8] = s * (x * z - y * w); o[9] = s * (y * z + x * w); o[10] = 1.0f - s * (x * x + y * y); o[11] = t[2];
}

// The bake stores x, y, z scaled by 32767 and keeps w >= 0, so w is the rest of the unit length.
static void unpack(const short s[3], float q[4]) {
  q[0] = s[0] / 32767.0f; q[1] = s[1] / 32767.0f; q[2] = s[2] / 32767.0f;
  q[3] = sqrtf(fmaxf(0.0f, 1.0f - q[0] * q[0] - q[1] * q[1] - q[2] * q[2]));
}

// a toward b by k along the shorter arc, renormalised. Neighbouring frames and 0.1 s fades are
// close enough that the straight mix's uneven speed does not show.
static void mix_q(const float a[4], const float b[4], float k, float o[4]) {
  float kb = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3] < 0.0f ? -k : k, ka = 1.0f - k;
  float x = ka * a[0] + kb * b[0], y = ka * a[1] + kb * b[1], z = ka * a[2] + kb * b[2], w = ka * a[3] + kb * b[3];
  float n = 1.0f / sqrtf(x * x + y * y + z * z + w * w);
  o[0] = x * n; o[1] = y * n; o[2] = z * n; o[3] = w * n;
}

// A clip's stored frames f0 and f1 mixed by k.
static void frames_pose(int clip, int f0, int f1, float k, Pose *o) {
  int first = soma77_clip_first[clip];
  const short *a = soma77_anim_q + (first + f0) * SOMA77_NA * 3, *b = soma77_anim_q + (first + f1) * SOMA77_NA * 3;
  for (int j = 0; j < SOMA77_NJ; j++) unpack(soma77_still_q + j * 3, o->q[j]);
  for (int i = 0; i < SOMA77_NA; i++) {
    float qa[4], qb[4];
    unpack(a + i * 3, qa);
    unpack(b + i * 3, qb);
    mix_q(qa, qb, k, o->q[soma77_anim_joint[i]]);
  }
  const float *ra = soma77_anim_root + (first + f0) * 3, *rb = soma77_anim_root + (first + f1) * 3;
  for (int r = 0; r < 3; r++) o->root[r] = ra[r] + (rb[r] - ra[r]) * k;
}

// Frame `frame` of a clip, clamped to the clip; a fraction mixes the two frames around it.
static void clip_pose(int clip, float frame, Pose *o) {
  int n = soma77_clip_frames[clip];
  frame = fminf(fmaxf(frame, 0.0f), (float)(n - 1));
  int f0 = (int)frame;
  frames_pose(clip, f0, f0 + 1 < n ? f0 + 1 : f0, frame - (float)f0, o);
}

// A looping clip at phase 0..1 of its cycle: the last frame mixes into the first.
static void loop_pose(int clip, float phase, Pose *o) {
  int n = soma77_clip_frames[clip];
  float frame = (phase - floorf(phase)) * (float)n;
  int f0 = (int)frame % n;
  frames_pose(clip, f0, (f0 + 1) % n, frame - floorf(frame), o);
}

// Height of the lowest foot joint of a pose in the model.
static float foot_low(const Pose *p) {
  float g[SOMA77_NJ][12], low = 1e9f;
  for (int j = 0; j < SOMA77_NJ; j++) {
    int par = soma77_parent[j];
    float l[12];
    local34(p->q[j], par < 0 ? p->root : soma77_offset + j * 3, l);
    if (par >= 0) mul34(g[par], l, g[j]); else memcpy(g[j], l, sizeof l);
  }
  for (int i = 0; i < (int)sizeof soma77_foot; i++) low = fminf(low, g[soma77_foot[i]][7]);
  return low;
}

// The landing clip at `frame`, its squat scaled to the share k: every joint and the root mixed
// from the clip's last frame `up` (standing, the feet where they are in the whole clip) toward
// the frame. Scaled angles shorten the legs less than the scaled root comes down, so the root is
// put where the lowest foot joint is at the height `low`.
static void land_pose(float frame, float k, const Pose *up, float low, Pose *o) {
  Pose sq;
  clip_pose(SOMA77_CLIP_LANDING, frame, &sq);
  for (int j = 0; j < SOMA77_NJ; j++) mix_q(up->q[j], sq.q[j], k, o->q[j]);
  for (int r = 0; r < 3; r++) o->root[r] = up->root[r] + (sq.root[r] - up->root[r]) * k;
  o->root[1] += low - foot_low(o);
}

// The pose for the movement state:
//   ground  the standing frame, facing the view.
//   walk    the walk cycle while the ground speed is above WALK_START, advanced by the distance
//           covered over the clip's stride, so the feet hold the ground at any speed. The body
//           turns toward its motion; moving backward it keeps facing the view (within 90 degrees)
//           and the cycle runs in reverse.
//   uphill  the climb cycle instead, while the motion rises steeper than UPHILL_ON and the game's
//           slow-down has it under UPHILL_SLOW: the clip's stride is a fifth of the walk's, so at
//           more speed the walk cycle stays. Its feet stand on a 36 degree incline. Phase and
//           facing are the walk's; backward stays the reversed walk.
//   air     a flight frame of the jump clip picked by vertical speed: lift-off at +jump_speed, the
//           apex at 0, touchdown at -jump_speed and below.
//   land    the landing clip (touchdown on straight legs, a squat, standing up), then ground. The
//           impact speed sets how much of the squat shows (LAND_FULL times jump_speed: all of it)
//           and how long it takes: a jump onto level ground shows half the joint angles in half
//           the time. A landing with ground speed goes to walk instead: the clip stands still
//           and would slide.
//   crouch  while the game crouches on the ground: a single crouched frame when standing, and the
//           crouch cycle when moving, advanced by distance over its own stride. It takes the place
//           of ground, walk, uphill and land; phase, facing and backward are the walk's.
//   slide   while the game slides on the ground (it has no friction and keeps its speed): the
//           kneeling slide loop, played in time. It comes before every other ground state. The
//           body faces the motion as in walk; the walk's phase stands still.
//   gdash   while the game's ground dash runs on the ground: the lunge clip, its frame picked by
//           the dash's progress, so the clip ends where the dash does. It comes after the slide
//           and before the other ground states. Facing as in walk; the walk's phase stands still.
//   adash   while the game's air dash runs off the ground: the leap clip, its frame picked by the
//           dash's progress. The body turns toward the motion as in walk and the air state keeps
//           that facing afterwards. It ends in air (at the apex frame: the dash holds height) or,
//           on a landing, as air does.
//   djump   off the ground in the airtime a dash jump started: the long-jump clip, its frame picked
//           by vertical speed as in air, with the dash jump's lift-off speed in place of the jump's
//           (take-off split at +speed, legs drawn up at the apex, both feet ahead at -speed and
//           below). Facing as in adash. An air dash inside it shows adash and comes back here; an
//           upward kick fades to the frame of the new speed. A landing leaves it as air does.
//   ddash   off the ground from the tick of a down dash while the body still falls at more than
//           half the down dash's speed: the plunge clip (stretched body, one arm swung down from
//           overhead), played in time from the first frame and held on the last. The facing is
//           held as in air (the down dash has no horizontal speed). It comes before adash and
//           djump; an air dash, an upward kick or a wall hold ends it (to adash, air or djump) and
//           it does not come back in that airtime. A landing leaves it as air does.
//   ajump   off the ground from the frame of an air jump: the tuck jump clip, its frame picked by
//           vertical speed as in air (stretched body at +jump_speed, knees drawn up at the apex,
//           legs down again at -jump_speed and below). The facing is held as in air. It comes after
//           ddash and adash and before djump; an air dash, a down dash or another kick (wall jump,
//           pad) ends it and it does not come back without a new air jump. A landing leaves it as
//           air does.
//   wjump   off the ground from the frame of a wall jump: the push-off clip, its frame picked by
//           vertical speed as in air (body stretched away from the wall with the feet toward it
//           at +jump_speed, a half tuck at the apex, legs down at -jump_speed and below). The body
//           turns to face the wall it jumped from. It comes after ddash and before ajump, adash
//           and djump; an air dash, a down dash, an air jump or a pad's kick ends it and it does
//           not come back without a new wall jump. A landing leaves it as air does.
//   whold   off the ground while the game's wall hold acts (falling while pushing into a wall:
//           the height pinned, then a slow slip): the cling loop, played in time, knees and hands
//           toward the wall. The body turns to face the wall. It comes after ddash and before
//           every other air state; a wall jump (to wjump), an air jump (to ajump), an air dash or
//           letting go of the wall (to air, or djump in a dash jump's airtime) ends it. A landing
//           leaves it as air does.
//   mantle  while the game's mantle carries the body (straight up beside the wall, then over the
//           edge, 0.2 to 0.5 s by the ledge's height): the climb clip, its frame picked by the
//           mantle's progress, so the clip ends, standing, where the mantle does. A knee comes up,
//           the hands reach ahead and press down, the trailing leg follows. The body turns to face
//           the ledge. It comes before every other state, on the ground or off it. The mantle ends
//           on the ground: to walk at speed, to the slide on a mantle glide, else to ground,
//           without the landing recovery.
//   fall    off the ground without a jump (walked or slid off a ledge, after AIR_GRACE), or in
//           any jump's airtime once the body falls faster than FALL_OVER times its lift-off
//           speed, where the jump clips would hold their last frame: the fall loop, played in
//           time from its first frame (arms out to the sides, legs trailing, then the arms drawn
//           in and the legs under the body, and back). The facing is held as in air. It comes
//           after ddash and whold; a wall jump, an air jump, an air dash or a pad's kick ends it
//           (to wjump, ajump, adash, air or djump). A landing leaves it as air does.
//   bhop    off the ground from a jump that follows a landing at once (Space held: the game jumps
//           on the first tick on the ground and keeps the speed), with ground speed: the leap
//           clip, its frame picked by vertical speed as in air (push-off with one leg behind at
//           +jump_speed, the legs split at the apex, the front foot reaching down at -jump_speed
//           and below). The clip holds the leap twice, the second mirrored, and every hop takes
//           the other half, so the leading leg alternates. The body turns toward the motion as in
//           walk (air strafing turns it). It comes after wjump and ajump and before adash and
//           djump; an air dash, an air jump, a wall jump, a down dash or a pad's kick ends it, the
//           fall takes over as from any jump, and the next hop starts it again through the fade.
//           A landing leaves it as air does. The first jump of a chain is the jump clip.
// An upward kick in the air from a pad fades to the lift-off frame again.
static void live_pose(const RigMove *mv, float feet_y, float dt) {
  float hs = sqrtf(mv->vf * mv->vf + mv->vr * mv->vr);
  // The slope under the motion is rise over run. The rise is read off the feet: on a climb the game
  // leaves the ground every other tick and zeroes vel.y on each return. Both are smoothed at one
  // rate, so their ratio holds from the first step out of a stand.
  if (dt > 0.0f) {
    float k = fminf(RISE_RATE * dt, 1.0f);
    rig.rise += (fminf(fmaxf((feet_y - rig.last_y) / dt, -RISE_MAX), RISE_MAX) - rig.rise) * k;
    rig.run += (hs - rig.run) * k;
  }
  rig.last_y = feet_y;
  if (mv->mantle > 0.0f) rig.rise = 0.0f;   // the mantle's rise is not a slope: no climb cycle on the ledge
  int kicked = !mv->grounded && mv->vy - rig.last_vy > 0.25f * mv->jump_speed;
  float hit = -rig.last_vy;   // on a landing: the speed of the last frame in the air
  rig.last_vy = mv->vy;
  int next = rig.state;
  rig.slide_t = mv->slide ? 0.0f : rig.slide_t + dt;
  rig.hold_t = mv->whold > rig.whold ? 0.0f : rig.hold_t + dt;
  rig.whold = mv->whold;
  if (mv->mantle > 0.0f) {
    rig.air_t = rig.flight = 0.0f;
    next = ST_MANTLE;
  } else if (mv->grounded) {
    if (rig.air_t > 0.0f) { rig.flight = rig.air_t; rig.gnd_t = 0.0f; }
    rig.air_t = 0.0f;
    rig.gnd_t += dt;
    int moving = rig.state == ST_WALK || rig.state == ST_UPHILL || rig.state == ST_CROUCH_MOVE || rig.state == ST_SLIDE || rig.state == ST_GDASH, up = rig.state == ST_UPHILL;
    int fast = hs > (moving ? WALK_STOP : WALK_START);
    if (fast) { if (mv->vf < -0.3f * hs) rig.back = 1; else if (mv->vf > 0.3f * hs) rig.back = 0; }
    if (rig.slide_t < SLIDE_GRACE) next = ST_SLIDE;
    else if (mv->dash > 0.0f) next = ST_GDASH;
    else if (fast) {
      if (mv->crouch) next = ST_CROUCH_MOVE;
      else next = !rig.back && rig.rise > (up ? UPHILL_OFF : UPHILL_ON) * rig.run && hs < (up ? UPHILL_FAST : UPHILL_SLOW) ? ST_UPHILL : ST_WALK;
    }
    else if (mv->crouch) next = ST_CROUCH;
    else if (moving || rig.state == ST_CROUCH || rig.state == ST_MANTLE) next = ST_GROUND;
    else if (rig.state >= ST_DDASH || rig.state == ST_AIR) {
      next = ST_LAND;
      rig.land = fminf(fmaxf(hit / (LAND_FULL * mv->jump_speed), LAND_MIN), 1.0f);
      clip_pose(SOMA77_CLIP_LANDING, (float)soma77_clip_frames[SOMA77_CLIP_LANDING], &rig.land_up);
      rig.land_low = foot_low(&rig.land_up);
    }
    else if (rig.state == ST_LAND && rig.state_t * SOMA77_FPS >= fmaxf(rig.land, LAND_QUICK) * (float)(soma77_clip_frames[SOMA77_CLIP_LANDING] - 1)) next = ST_GROUND;
  } else {
    // A hop of a chain: a ground jump right after a touchdown. The game lands at the end of one tick and jumps at
    // the start of the next, so a frame shows the ground for one call or not at all (then the fall turns into the kick).
    int hop = kicked && mv->ajump <= rig.ajump && mv->wjump <= rig.wjump && mv->djump <= 0.0f && mv->adash <= 0.0f &&
              fabsf(mv->vy - mv->jump_speed) < 0.25f * mv->jump_speed && hs > BHOP_SPEED &&
              (rig.air_t > 0.0f ? rig.air_t > BHOP_AIR && hit > 0.0f : rig.gnd_t < BHOP_GAP && rig.flight > BHOP_AIR);
    if (hop) { rig.air_t = 0.0f; rig.side ^= 1; }
    rig.air_t += dt;
    if (mv->ddash > 0.0f && mv->adash <= 0.0f && mv->vy < -0.5f * mv->ddash && (rig.state == ST_DDASH || !rig.ddash)) next = ST_DDASH;
    else if (mv->whold > 0.0f && rig.hold_t < HOLD_GRACE && mv->vy <= 0.0f && mv->adash <= 0.0f) next = ST_WHOLD;
    else if (mv->adash <= 0.0f && !kicked && mv->wjump <= rig.wjump && mv->ajump <= rig.ajump &&
             (rig.state == ST_FALL || mv->vy < -FALL_OVER * fmaxf(mv->djump, mv->jump_speed) ||
              (rig.state <= ST_LAND && rig.state != ST_AIR && rig.air_t > AIR_GRACE && mv->vy <= 0.0f))) next = ST_FALL;
    else if (mv->adash <= 0.0f && (mv->wjump > rig.wjump || (rig.state == ST_WJUMP && !kicked && mv->ajump <= rig.ajump))) next = ST_WJUMP;
    else if (mv->adash <= 0.0f && (mv->ajump > rig.ajump || (rig.state == ST_AJUMP && !kicked))) next = ST_AJUMP;
    else if (mv->adash <= 0.0f && (hop || (rig.state == ST_BHOP && !kicked))) {
      next = ST_BHOP;
      if (mv->vf < -0.3f * hs) rig.back = 1; else if (mv->vf > 0.3f * hs) rig.back = 0;
    }
    else if (mv->adash > 0.0f || mv->djump > 0.0f) {
      next = mv->adash > 0.0f ? ST_ADASH : ST_DJUMP;
      if (mv->vf < -0.3f * hs) rig.back = 1; else if (mv->vf > 0.3f * hs) rig.back = 0;
    } else if (kicked || rig.air_t > AIR_GRACE || rig.state >= ST_DDASH) next = ST_AIR;
  }
  rig.ddash = mv->ddash > 0.0f;
  rig.ajump = mv->ajump;
  int rekick = kicked && (rig.state == ST_AIR || rig.state == ST_DJUMP || rig.state == ST_AJUMP || rig.state == ST_WJUMP || rig.state == ST_BHOP);
  rig.wjump = mv->wjump;
  if (next != rig.state || rekick) {
    rig.from = rig.cur;
    rig.state = next;
    rig.state_t = rig.blend = 0.0f;
  } else {
    rig.state_t += dt;
    rig.blend += dt;
  }
  // The facing: toward the motion while walking or dashing, back to the view when standing, toward the wall in a wall jump or a wall hold, toward the ledge in a mantle, else held in the air.
  if (rig.state < ST_AIR || rig.state >= ST_WJUMP) {
    float face = 0.0f;
    if (rig.state == ST_WJUMP || rig.state == ST_WHOLD || rig.state == ST_MANTLE) face = mv->wall;
    else if (rig.state == ST_SLIDE || rig.state == ST_BHOP) face = hs > WALK_STOP ? (rig.back ? atan2f(-mv->vr, -mv->vf) : atan2f(mv->vr, mv->vf)) : rig.face;   // stopped against a wall: as it is
    else if (rig.state != ST_GROUND && rig.state != ST_CROUCH) {
      face = rig.back ? atan2f(-mv->vr, -mv->vf) : atan2f(mv->vr, mv->vf);
      if (rig.state < ST_GDASH) {
        float stride = rig.state == ST_UPHILL ? SOMA77_UPHILL_STRIDE : rig.state == ST_CROUCH_MOVE ? SOMA77_CROUCH_STRIDE : SOMA77_WALK_STRIDE;
        rig.phase += (rig.back ? -hs : hs) / stride * dt;
        rig.phase -= floorf(rig.phase);
      }
    }
    float turn = face - rig.face;
    turn -= 2.0f * PI * floorf(turn / (2.0f * PI) + 0.5f);   // the short way round
    rig.face += turn * fminf(FACE_RATE * dt, 1.0f);
  }
  Pose target, *o = rig.blend < BLEND_TIME ? &target : &rig.cur;
  if (rig.state == ST_GROUND) clip_pose(SOMA77_CLIP_STAND, 0.0f, o);
  else if (rig.state == ST_WALK) loop_pose(SOMA77_CLIP_WALK, rig.phase, o);
  else if (rig.state == ST_UPHILL) loop_pose(SOMA77_CLIP_UPHILL, rig.phase, o);
  else if (rig.state == ST_CROUCH) clip_pose(SOMA77_CLIP_CROUCH_IDLE, 0.0f, o);
  else if (rig.state == ST_CROUCH_MOVE) loop_pose(SOMA77_CLIP_CROUCH, rig.phase, o);
  else if (rig.state == ST_SLIDE) loop_pose(SOMA77_CLIP_SLIDE, rig.state_t * SOMA77_FPS / (float)soma77_clip_frames[SOMA77_CLIP_SLIDE], o);
  else if (rig.state == ST_GDASH) clip_pose(SOMA77_CLIP_GDASH, mv->dash * (float)(soma77_clip_frames[SOMA77_CLIP_GDASH] - 1), o);
  else if (rig.state == ST_ADASH) clip_pose(SOMA77_CLIP_ADASH, mv->adash * (float)(soma77_clip_frames[SOMA77_CLIP_ADASH] - 1), o);
  else if (rig.state == ST_DDASH) clip_pose(SOMA77_CLIP_DDASH, rig.state_t * SOMA77_FPS, o);
  else if (rig.state == ST_DJUMP) {
    float u = fminf(fmaxf((mv->djump - mv->vy) / (2.0f * mv->djump), 0.0f), 1.0f);
    clip_pose(SOMA77_CLIP_DJUMP, u * (float)(soma77_clip_frames[SOMA77_CLIP_DJUMP] - 1), o);
  }
  else if (rig.state == ST_AJUMP) {
    float u = fminf(fmaxf((mv->jump_speed - mv->vy) / (2.0f * mv->jump_speed), 0.0f), 1.0f);
    clip_pose(SOMA77_CLIP_AJUMP, u * (float)(soma77_clip_frames[SOMA77_CLIP_AJUMP] - 1), o);
  }
  else if (rig.state == ST_WJUMP) {
    float u = fminf(fmaxf((mv->jump_speed - mv->vy) / (2.0f * mv->jump_speed), 0.0f), 1.0f);
    clip_pose(SOMA77_CLIP_WJUMP, u * (float)(soma77_clip_frames[SOMA77_CLIP_WJUMP] - 1), o);
  }
  else if (rig.state == ST_WHOLD) loop_pose(SOMA77_CLIP_WHOLD, rig.state_t * SOMA77_FPS / (float)soma77_clip_frames[SOMA77_CLIP_WHOLD], o);
  else if (rig.state == ST_MANTLE) clip_pose(SOMA77_CLIP_MANTLE, mv->mantle * (float)(soma77_clip_frames[SOMA77_CLIP_MANTLE] - 1), o);
  else if (rig.state == ST_FALL) loop_pose(SOMA77_CLIP_FALL, rig.state_t * SOMA77_FPS / (float)soma77_clip_frames[SOMA77_CLIP_FALL], o);
  else if (rig.state == ST_BHOP) {
    int n = soma77_clip_frames[SOMA77_CLIP_BHOP] / 2, f0;
    float frame = fminf(fmaxf((mv->jump_speed - mv->vy) / (2.0f * mv->jump_speed), 0.0f), 1.0f) * (float)(n - 1);
    f0 = (int)frame;
    frames_pose(SOMA77_CLIP_BHOP, rig.side * n + f0, rig.side * n + (f0 + 1 < n ? f0 + 1 : f0), frame - (float)f0, o);
  }
  else if (rig.state == ST_AIR) {
    float u = fminf(fmaxf((mv->jump_speed - mv->vy) / (2.0f * mv->jump_speed), 0.0f), 1.0f);
    clip_pose(SOMA77_CLIP_JUMP, u * SOMA77_JUMP_LAND, o);
  } else land_pose(rig.state_t * SOMA77_FPS / fmaxf(rig.land, LAND_QUICK), rig.land, &rig.land_up, rig.land_low, o);
  if (o == &rig.cur) return;
  float k = rig.blend / BLEND_TIME;
  k = k * k * (3.0f - 2.0f * k);
  for (int j = 0; j < SOMA77_NJ; j++) mix_q(rig.from.q[j], target.q[j], k, rig.cur.q[j]);
  for (int r = 0; r < 3; r++) rig.cur.root[r] = rig.from.root[r] + (target.root[r] - rig.from.root[r]) * k;
}

void player_rig_init(void) {
  // The baked arrays are uploaded as they are; the mesh is never unloaded, so nothing frees them.
  rig.mesh.vertexCount = SOMA77_NV;
  rig.mesh.triangleCount = SOMA77_NI / 3;
  rig.mesh.vertices = (float *)soma77_pos;
  rig.mesh.indices = (unsigned short *)soma77_index;
  rig.mesh.boneIndices = (unsigned char *)soma77_joint;
  rig.mesh.boneWeights = (float *)soma77_weight;
  UploadMesh(&rig.mesh, false);
  rig.mat = LoadMaterialDefault();
  rig.mat.shader = LoadShaderFromMemory(skin_vs, skin_fs);
  rig.mat.maps[MATERIAL_MAP_DIFFUSE].color = (Color){ 184, 199, 219, 255 };   // the traced capsule's colour
  rig.bone_loc = GetShaderLocation(rig.mat.shader, "u_bone");
  rig.exposure_loc = GetShaderLocation(rig.mat.shader, "u_exposure");
  rig.sky_loc = GetShaderLocation(rig.mat.shader, "u_sky_gain");
  GLuint sky = glGetUniformBlockIndex(rig.mat.shader.id, "Sky");
  if (sky != GL_INVALID_INDEX) glUniformBlockBinding(rig.mat.shader.id, sky, 0);

  Tri *t = malloc(sizeof(Tri) * RIG_NT);
  for (int i = 0; i < RIG_MESH_NT; i++) {
    const float *a = soma77_pos + 3 * soma77_index[3 * i], *b = soma77_pos + 3 * soma77_index[3 * i + 1],
                *c = soma77_pos + 3 * soma77_index[3 * i + 2];
    t[i] = (Tri){ { a[0], a[1], a[2] }, { b[0], b[1], b[2] }, { c[0], c[1], c[2] }, WHITE, 0 };
  }
  // The knife's faces go into the tree where the bind pose has the hand: the joint's matrix
  // there is the inverse of its inverse bind matrix (a rotation and a shift).
  const float *ib = soma77_inv_bind + (SOMA77_RIGHT_SHOULDER + 3) * 12;
  float hb[12], kb[4][3];
  for (int r = 0; r < 3; r++) {
    for (int c = 0; c < 3; c++) hb[r * 4 + c] = ib[c * 4 + r];
    hb[r * 4 + 3] = -(ib[r] * ib[3] + ib[4 + r] * ib[7] + ib[8 + r] * ib[11]);
  }
  knife_place(hb, kb);
  for (int i = 0; i < 4; i++) {
    const float *a = kb[knife_face[i][0]], *b = kb[knife_face[i][1]], *c = kb[knife_face[i][2]];
    t[RIG_MESH_NT + i] = (Tri){ { a[0], a[1], a[2] }, { b[0], b[1], b[2] }, { c[0], c[1], c[2] }, WHITE, 0 };
  }
  // bvh_build only allocates when it is handed no storage.
  rig.bvh.nodes = rig.nodes;
  rig.bvh.order = rig.order;
  bvh_build(&rig.bvh, t, RIG_NT);
  free(t);
  for (int i = 0; i < rig.bvh.node_count; i++) rig.gid[i] = rig.nodes[i].count == 0 ? (short)rig.inner++ : -1;
  assert(rig.inner > 0 && rig.inner < RIG_NT);
  // The knife layer's chain: hips, spine 1 to 3 (the chest), then the right shoulder, upper arm, forearm and hand in a row.
  enum { SH = SOMA77_RIGHT_SHOULDER };
  assert(soma77_parent[SH] == 3 && soma77_parent[3] == 2 && soma77_parent[2] == 1 && soma77_parent[1] == 0 &&
         soma77_parent[SH + 1] == SH && soma77_parent[SH + 2] == SH + 1 && soma77_parent[SH + 3] == SH + 2);
}

void player_rig_reset(void) { rig.traced = -1; }

// The body's rows of the two textures. Layout, in texels from the start of each block of rows:
//   nodes: 0 = (box lo, root entry), 1 = (box hi, 0), 4 + 4 g = entry g, as bvh_upload writes them
//   tris:  pad + 3 k = triangle k in leaf order, pad chosen so the triangle's index is whole
static void trace_upload(const Bvh *world) {
  static float wp[SOMA77_NV][3];
  for (int v = 0; v < SOMA77_NV; v++) {
    const float *p = soma77_pos + 3 * v, *w = soma77_weight + 4 * v;
    float o[3] = { 0, 0, 0 };
    for (int k = 0; k < 4; k++) {
      if (w[k] == 0.0f) continue;
      const float *m = rig.bone[soma77_joint[4 * v + k]];
      for (int r = 0; r < 3; r++) o[r] += w[k] * (m[4 * r] * p[0] + m[4 * r + 1] * p[1] + m[4 * r + 2] * p[2] + m[4 * r + 3]);
    }
    wp[v][0] = o[0]; wp[v][1] = o[1]; wp[v][2] = o[2];
  }
  int tri_row = world->tri_tex.height - BODY_TRI_ROWS, node_row = world->node_tex.height - BODY_NODE_ROWS;
  int tri0 = (tri_row * DATA_TEX_W + 2) / 3;            // index of the body's first triangle
  int pad = 3 * tri0 - tri_row * DATA_TEX_W;
  int entry0 = node_row * (DATA_TEX_W / 4) + 1;         // entry of the body's root
  // Leaves first: the triangle texels, and each triangle's box into lo/hi by leaf position.
  static float lo[RIG_NT][3], hi[RIG_NT][3];
  // A knife out of the hand leaves its four faces as points at the hand joint: no ray hits them.
  const float hj[3] = { rig.hand[3], rig.hand[7], rig.hand[11] };
  for (int k = 0; k < RIG_NT; k++) {
    int id = rig.order[k];
    const float *a, *b, *c;
    if (id < RIG_MESH_NT) {
      const unsigned short *ix = soma77_index + 3 * id;
      a = wp[ix[0]]; b = wp[ix[1]]; c = wp[ix[2]];
    } else if (rig.knife_on) {
      const unsigned char *ix = knife_face[id - RIG_MESH_NT];
      a = rig.knife[ix[0]]; b = rig.knife[ix[1]]; c = rig.knife[ix[2]];
    } else a = b = c = hj;
    float *o = rig.tri_buf + 4 * (pad + 3 * k);
    for (int r = 0; r < 3; r++) {
      o[r] = a[r]; o[4 + r] = b[r] - a[r]; o[8 + r] = c[r] - a[r];
      lo[k][r] = fminf(a[r], fminf(b[r], c[r]));
      hi[k][r] = fmaxf(a[r], fmaxf(b[r], c[r]));
    }
  }
  // Refit. A node's children were allocated after it, so the reverse order visits them first.
  for (int i = rig.bvh.node_count - 1; i >= 0; i--) {
    BvhNode *nd = &rig.nodes[i];
    int f = (int)nd->left_or_first;
    if (nd->count > 0) {
      nd->lo = (Vector3){ lo[f][0], lo[f][1], lo[f][2] };
      nd->hi = (Vector3){ hi[f][0], hi[f][1], hi[f][2] };
      for (int k = f + 1; k < f + (int)nd->count; k++) {
        nd->lo = Vector3Min(nd->lo, (Vector3){ lo[k][0], lo[k][1], lo[k][2] });
        nd->hi = Vector3Max(nd->hi, (Vector3){ hi[k][0], hi[k][1], hi[k][2] });
      }
    } else {
      nd->lo = Vector3Min(rig.nodes[f].lo, rig.nodes[f + 1].lo);
      nd->hi = Vector3Max(rig.nodes[f].hi, rig.nodes[f + 1].hi);
    }
  }
  BvhNode *out = (BvhNode *)rig.node_buf;
  out[0] = (BvhNode){ rig.nodes[0].lo, (float)entry0, rig.nodes[0].hi, 0.0f };
  for (int i = 0; i < rig.bvh.node_count; i++) {
    if (rig.gid[i] < 0) continue;
    int f = (int)rig.nodes[i].left_or_first;
    for (int c = 0; c < 2; c++) {
      BvhNode ch = rig.nodes[f + c];
      ch.left_or_first = ch.count == 0 ? (float)(entry0 + rig.gid[f + c]) : (float)(tri0 + (int)ch.left_or_first);
      out[2 + 2 * rig.gid[i] + c] = ch;
    }
  }
  // The triangles go first: between the two calls nothing draws, so no ray sees half a body.
  rlUpdateTexture(world->tri_tex.id, 0, tri_row, DATA_TEX_W, BODY_TRI_ROWS, PIXELFORMAT_UNCOMPRESSED_R32G32B32A32, rig.tri_buf);
  rlUpdateTexture(world->node_tex.id, 0, node_row, DATA_TEX_W, BODY_NODE_ROWS, PIXELFORMAT_UNCOMPRESSED_R32G32B32A32, rig.node_buf);
}

void player_rig_untrace(const Bvh *world) {
  if (rig.traced == 0) return;
  const float none[8] = { 0 };
  rlUpdateTexture(world->node_tex.id, 0, world->node_tex.height - BODY_NODE_ROWS, 2, 1, PIXELFORMAT_UNCOMPRESSED_R32G32B32A32, none);
  rig.traced = 0;
}

// Quaternions (x, y, z, w): o = a b; v turned by q; the shortest turn that takes the unit vector a onto b.
static void qmul(const float a[4], const float b[4], float o[4]) {
  float x = a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1], y = a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0];
  float z = a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3], w = a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2];
  o[0] = x; o[1] = y; o[2] = z; o[3] = w;
}
static void qrot(const float q[4], const float v[3], float o[3]) {
  float tx = 2.0f * (q[1] * v[2] - q[2] * v[1]), ty = 2.0f * (q[2] * v[0] - q[0] * v[2]), tz = 2.0f * (q[0] * v[1] - q[1] * v[0]);
  float x = v[0] + q[3] * tx + q[1] * tz - q[2] * ty, y = v[1] + q[3] * ty + q[2] * tx - q[0] * tz, z = v[2] + q[3] * tz + q[0] * ty - q[1] * tx;
  o[0] = x; o[1] = y; o[2] = z;
}
static void qarc(const float a[3], const float b[3], float o[4]) {
  float x = a[1] * b[2] - a[2] * b[1], y = a[2] * b[0] - a[0] * b[2], z = a[0] * b[1] - a[1] * b[0];
  float w = 1.0f + a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
  if (w < 1e-4f) {   // opposite: half a turn about any axis across a
    w = 0.0f;
    if (fabsf(a[0]) < 0.9f) { x = 0.0f; y = -a[2]; z = a[1]; } else { x = -a[1]; y = a[0]; z = 0.0f; }
  }
  float n = 1.0f / sqrtf(x * x + y * y + z * z + w * w);
  o[0] = x * n; o[1] = y * n; o[2] = z * n; o[3] = w * n;
}
static float norm3(float v[3]) {
  float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
  if (l > 1e-6f) { v[0] /= l; v[1] /= l; v[2] /= l; }
  return l;
}

// The right arm from the shoulder joint's rotation qs (in the model) and the upper arm joint's
// place s: the elbow e, the knife's base in the fist g (KNIFE_PALM past the wrist), and the
// model rotations of the upper arm and the forearm.
static void arm_fk(const float qs[4], const float s[3], const float qa[4], const float qf[4], float e[3], float g[3], float ga[4], float gf[4]) {
  const float *oe = soma77_offset + (SOMA77_RIGHT_SHOULDER + 2) * 3, *ow = soma77_offset + (SOMA77_RIGHT_SHOULDER + 3) * 3;
  float v[3], l = sqrtf(ow[0] * ow[0] + ow[1] * ow[1] + ow[2] * ow[2]), k = (l + KNIFE_PALM) / l;
  float og[3] = { ow[0] * k, ow[1] * k, ow[2] * k };
  qmul(qs, qa, ga);
  qrot(ga, oe, v);
  for (int r = 0; r < 3; r++) e[r] = s[r] + v[r];
  qmul(ga, qf, gf);
  qrot(gf, og, v);
  for (int r = 0; r < 3; r++) g[r] = e[r] + v[r];
}

// The knife layer: the right arm (shoulder, upper arm, forearm, hand) over whatever the movement
// state shows; no other joint is touched. The arm's rotations come from the knife clip, by the
// knife's mode:
//   guard   frame 0, the hand ahead of the right shoulder.
//   stab    frames 0 to the thrust's end, by how far out the game's thrust is.
//   swipe   the swipe part, out to the right and across to the left, by the swipe's progress.
//   aim     the throw part's first frame, the hand cocked beside the head. The return flight's
//           catch uses it too.
//   thrown  the throw part in time from the release; at its end the arm goes back to the
//           movement clip's until the knife flies back.
// While the hand holds the knife (every mode but thrown) the upper arm and the forearm are then
// turned so that the knife's base in the fist is where the game has it (two-bone IK; the elbow
// keeps the side the clip's pose bends to). The game places the knife in view space, in part
// beyond the arm's length (the aim point, the left end of a swipe, the stab's 1.2 m thrust):
// there the arm is straight toward it and the fist stays short. A change of mode cross-fades
// over KNIFE_FADE from the arm shown. w is the model's place in the world.
static void knife_layer(const RigMove *mv, const float w[12], float dt, Pose *p) {
  enum { SH = SOMA77_RIGHT_SHOULDER };
  _Static_assert(SOMA77_KNIFE_SWIPE > 1 && SOMA77_KNIFE_THROW > SOMA77_KNIFE_SWIPE + 1, "the knife clip's parts");
  int mode = mv->knife, n = soma77_clip_frames[SOMA77_CLIP_KNIFE];
  if (mode == RIG_KNIFE_THROWN && mv->knife_u * SOMA77_FPS >= (float)(n - 1 - SOMA77_KNIFE_THROW)) mode = RIG_KNIFE_NONE;
  float q[4][4];
  if (mode == RIG_KNIFE_NONE) memcpy(q, p->q[SH], sizeof q);
  else {
    Pose c;
    float u = fminf(fmaxf(mv->knife_u, 0.0f), 1.0f);
    clip_pose(SOMA77_CLIP_KNIFE, mode == RIG_KNIFE_STAB ? u * (float)(SOMA77_KNIFE_SWIPE - 1) :
              mode == RIG_KNIFE_SWIPE ? (float)SOMA77_KNIFE_SWIPE + u * (float)(SOMA77_KNIFE_THROW - SOMA77_KNIFE_SWIPE - 1) :
              mode == RIG_KNIFE_THROWN ? (float)SOMA77_KNIFE_THROW + mv->knife_u * SOMA77_FPS :
              mode == RIG_KNIFE_GUARD ? 0.0f : (float)SOMA77_KNIFE_THROW, &c);
    memcpy(q, c.q[SH], sizeof q);
  }
  // The chain down to the upper arm joint, in the model: hips, three spine joints, shoulder.
  float qs[4], s[3], v[3];
  memcpy(qs, p->q[0], sizeof qs);
  memcpy(s, p->root, sizeof s);
  for (int j = 1; j <= 5; j++) {
    int jt = j <= 3 ? j : SH + j - 4;
    qrot(qs, soma77_offset + jt * 3, v);
    for (int r = 0; r < 3; r++) s[r] += v[r];
    if (j <= 4) qmul(qs, j <= 3 ? p->q[j] : q[0], qs);
  }
  float e[3], g[3], ga[4], gf[4];
  int hold = mode != RIG_KNIFE_NONE && mode != RIG_KNIFE_THROWN;
  if (hold) {
    arm_fk(qs, s, q[1], q[2], e, g, ga, gf);
    // The game's point in the model.
    float dx = mv->grip.x - w[3], dz = mv->grip.z - w[11];
    float t[3] = { w[0] * dx + w[8] * dz - s[0], mv->grip.y - w[7] - s[1], w[2] * dx + w[10] * dz - s[2] };
    float ua[3] = { e[0] - s[0], e[1] - s[1], e[2] - s[2] }, fa[3] = { g[0] - e[0], g[1] - e[1], g[2] - e[2] };
    float l1 = norm3(ua), l2 = norm3(fa);
    float d = fminf(fmaxf(norm3(t), fabsf(l1 - l2) + 0.02f), (l1 + l2) * KNIFE_REACH);
    float along = ua[0] * t[0] + ua[1] * t[1] + ua[2] * t[2];
    float pole[3] = { ua[0] - along * t[0], ua[1] - along * t[1], ua[2] - along * t[2] };
    if (norm3(pole) < 1e-3f) {   // the clip's upper arm points at the target: the elbow goes down and out
      float dn = -t[1];
      pole[0] = -0.5f - dn * t[0]; pole[1] = -1.0f - dn * t[1]; pole[2] = -dn * t[2];
      norm3(pole);
    }
    float a = (l1 * l1 - l2 * l2 + d * d) / (2.0f * d), h = sqrtf(fmaxf(l1 * l1 - a * a, 0.0f));
    float ue[3], fe[3], d1[4], d2[4], f1[3], inv[4];
    for (int r = 0; r < 3; r++) { ue[r] = t[r] * a + pole[r] * h; fe[r] = t[r] * d - ue[r]; }
    norm3(ue); norm3(fe);
    qarc(ua, ue, d1);
    qrot(d1, fa, f1);
    qarc(f1, fe, d2);
    qmul(d1, ga, ga);
    qmul(d1, gf, gf);
    qmul(d2, gf, gf);
    inv[0] = -qs[0]; inv[1] = -qs[1]; inv[2] = -qs[2]; inv[3] = qs[3];
    qmul(inv, ga, q[1]);
    inv[0] = -ga[0]; inv[1] = -ga[1]; inv[2] = -ga[2]; inv[3] = ga[3];
    qmul(inv, gf, q[2]);
  }
  if (rig.kn < 0) rig.kn_blend = KNIFE_FADE;
  else if (mode != rig.kn) { memcpy(rig.kn_from, rig.kn_q, sizeof rig.kn_from); rig.kn_blend = 0.0f; }
  else rig.kn_blend += dt;
  rig.kn = mode;
  if (rig.kn_blend < KNIFE_FADE) {
    float k = rig.kn_blend / KNIFE_FADE;
    k = k * k * (3.0f - 2.0f * k);
    for (int i = 0; i < 4; i++) mix_q(rig.kn_from[i], q[i], k, q[i]);
  }
  memcpy(rig.kn_q, q, sizeof q);
  memcpy(p->q[SH], q, sizeof q);
}

int player_rig_knife(Vector3 v[4]) {
  if (rig.knife_on) for (int i = 0; i < 4; i++) v[i] = (Vector3){ rig.knife[i][0], rig.knife[i][1], rig.knife[i][2] };
  return rig.knife_on;
}

int player_rig_hand(Vector3 *p) {
  *p = (Vector3){ rig.hand[3], rig.hand[7], rig.hand[11] };
  return 1;
}

void player_rig_pose(const Bvh *world, int trace, Vector3 feet, float yaw, int mode, float t, const RigMove *mv) {
  float dt = fminf(fmaxf(t - rig.last_t, 0.0f), 0.1f);
  rig.last_t = t;
  if (mode == RIG_LIVE) {
    // Coming from another mode: fade from its pose to standing. The first call has no pose to fade from.
    if (mode != rig.mode) {
      rig.from = rig.cur;
      rig.state = ST_GROUND;
      rig.state_t = rig.air_t = rig.last_vy = rig.rise = rig.run = rig.flight = 0.0f;
      rig.slide_t = rig.hold_t = SLIDE_GRACE;
      rig.last_y = feet.y;
      rig.blend = rig.mode < 0 ? BLEND_TIME : 0.0f;
    }
    live_pose(mv, feet.y, dt);
  } else if (mode == RIG_CLIP) {
    // Frames are held, as the enemy's are; the clip is not a loop, so it jumps where it wraps.
    clip_pose(SOMA77_CLIP_DANCE, (float)((int)(t * SOMA77_FPS) % soma77_clip_frames[SOMA77_CLIP_DANCE]), &rig.cur);
  } else {
    // T-pose: identity rotations, the root at its T-pose position.
    for (int j = 0; j < SOMA77_NJ; j++) { rig.cur.q[j][0] = rig.cur.q[j][1] = rig.cur.q[j][2] = 0.0f; rig.cur.q[j][3] = 1.0f; }
    memcpy(rig.cur.root, soma77_offset, sizeof rig.cur.root);
  }
  if (mode != RIG_LIVE) { rig.face = 0.0f; rig.kn = -1; }
  rig.mode = mode;
  // World = feet + yaw * model: the model's +Z (its front) onto the facing direction.
  yaw += rig.face;
  float fx = sinf(yaw), fz = -cosf(yaw);
  const float w[12] = { fz, 0, fx, feet.x, 0, 1, 0, feet.y, -fx, 0, fz, feet.z };
  // The knife arm goes over a copy: the state machine's fades start from its own pose.
  static Pose shown;
  const Pose *ps = &rig.cur;
  if (mode == RIG_LIVE) {
    shown = rig.cur;
    knife_layer(mv, w, dt, &shown);
    // First person: the body is only its shadow, and its arms are the ones the view shows (last frame's).
    if (mv->view && rig.view_clip >= 0) {
      memcpy(shown.q[VIEW_LEFT_ARM], rig.view_lq[0], sizeof rig.view_lq[0]);
      memcpy(shown.q[SOMA77_RIGHT_SHOULDER + 1], rig.view_lq[1], sizeof rig.view_lq[1]);
    }
    ps = &shown;
  }
  float g[SOMA77_NJ][12];
  for (int j = 0; j < SOMA77_NJ; j++) {
    int p = soma77_parent[j];
    float l[12];
    local34(ps->q[j], p < 0 ? ps->root : soma77_offset + j * 3, l);
    if (p >= 0) mul34(g[p], l, g[j]); else mul34(w, l, g[j]);
    mul34(g[j], soma77_inv_bind + j * 12, rig.bone[j]);
  }
  // The knife rides on the hand joint, whatever the arm does.
  memcpy(rig.hand, g[SOMA77_RIGHT_SHOULDER + 3], sizeof rig.hand);
  rig.knife_on = mv->knife_held;
  if (rig.knife_on) knife_place(rig.hand, rig.knife);
  if (!trace) { player_rig_untrace(world); return; }
  // A body that has not moved is already in the textures.
  if (rig.traced == 1 && rig.knife_sent == rig.knife_on && memcmp(rig.sent, rig.bone, sizeof rig.bone) == 0) return;
  trace_upload(world);
  memcpy(rig.sent, rig.bone, sizeof rig.bone);
  rig.knife_sent = rig.knife_on;
  rig.traced = 1;
}

// The mesh under bones, placed by m, under the world's light.
static void rig_draw(const Scene *s, const float bones[SOMA77_NJ][12], Matrix m) {
  SetShaderValueV(rig.mat.shader, rig.bone_loc, bones, SHADER_UNIFORM_VEC4, SOMA77_NJ * 3);
  SetShaderValue(rig.mat.shader, rig.exposure_loc, &s->light.exposure, SHADER_UNIFORM_FLOAT);
  SetShaderValue(rig.mat.shader, rig.sky_loc, &s->light.sky_gain, SHADER_UNIFORM_FLOAT);
  DrawMesh(rig.mesh, rig.mat, m);
}

void player_rig_draw(const Scene *s) {
  rig_draw(s, rig.bone, MatrixIdentity());
}

// The first-person arms: the same mesh in a second pose, fixed to the view instead of the feet, and
// drawn through a narrower field of view than the world's so the hands and the knife take the share
// of the screen they take in the reference (~/sequences/knife_refs/own/rec.mp4, labelled in own/MOVES.md).
// Each move is a clip: one track of keys per hand, timed from the reference at 60 fps. A key places a
// point of the palm on the screen (share of the width, share of the height from the top, m ahead),
// the hand's direction and its back, how the knife lies in it and how far the fingers are closed. The
// arm follows by two-bone IK, the wrist is held inside its range, and the fingers are closed joint by
// joint until they touch the knife (Kimodo's bakes leave them near still).
#define VIEW_FINGERS (VIEW_ARM - 3)
#define DEG (PI / 180.0f)
// Joint ranges, degrees [doc: AAOS normal ranges of motion; the thumb's CMC as Kapandji gives it]. Both hands
// are solved as a right hand in the hand joint's axes (-x along the fingers, +z the thumb's side, -y the
// palm); the left is the mirror. view_check.c tests every frame of every clip against the same numbers.
#define LIM_WRIST_FLEX 70.0f    // the palm toward the forearm
#define LIM_WRIST_EXT 65.0f     // the back of the hand toward it
#define LIM_WRIST_RADIAL 20.0f  // toward the thumb's side
#define LIM_WRIST_ULNAR 35.0f   // toward the pinky's
#define LIM_ELBOW 150.0f         // the elbow's flexion from straight
#define LIM_PRONATE 90.0f       // the forearm's turn from thumb-toward-the-shoulder, the palm turning down
#define LIM_SUPINATE 90.0f      // and up
#define LIM_MCP_LO (-20.0f)     // fingers: the knuckle
#define LIM_MCP_HI 90.0f
#define LIM_PIP_LO (-5.0f)      // the middle joint
#define LIM_PIP_HI 110.0f
#define LIM_DIP_LO (-5.0f)      // the end joint
#define LIM_DIP_HI 80.0f
#define LIM_SPLAY 20.0f         // a finger's knuckle to either side
#define LIM_THUMB_PALMAR_LO (-15.0f) // thumb: its metacarpal below the palm's plane
#define LIM_THUMB_PALMAR_HI 75.0f
#define LIM_THUMB_RADIAL_LO (-10.0f) // and from the fingers' direction toward the thumb's side
#define LIM_THUMB_RADIAL_HI 70.0f
#define LIM_THUMB_PAD 40.0f     // the pad's turn about the metacarpal away from facing the grip: the thumb opposes the fingers
#define LIM_THUMB_MCP_LO (-10.0f)
#define LIM_THUMB_MCP_HI 60.0f
#define LIM_THUMB_IP_LO (-15.0f)
#define LIM_THUMB_IP_HI 80.0f
// A digit's three closures run from its open pose to its shut one: fingers = knuckle, middle and end joint's
// flexion, then the knuckle's splay (which rides on the knuckle's closure); thumb = the metacarpal below
// the palm's plane, the two joints' flexion, then the metacarpal's angle toward the thumb's side.
static const float finger_open[4][4] = { { 2, 6, 4, -3 }, { 5, 8, 6, 0 }, { 8, 10, 8, 2 }, { 12, 14, 10, 6 } };   // [from KnifeIdle's open hand] index to pinky
static const float finger_shut[4] = { 85, 100, 65, 0 };   // [chosen] an empty fist stops earlier, on the palm
static const float thumb_open[4] = { 15, 5, 5, 35 };      // [chosen] relaxed beside the index
static const float thumb_out[4] = { -5, 0, 0, 50 };       // [chosen] the knife hand's: clear of the knife's plane under the palm
static const float thumb_shut[4] = { 35, 45, 55, 5 };     // [chosen] across the fingers of a fist
static const float thumb_beside[4] = { 40, 0, 0, 60 };    // [solved] the gripping hand's open thumb: down beside the grip, clear of the guard's end
static const float thumb_wrap[4] = { 45, 50, 60, 5 };     // [solved] and closed: across the grip's far side behind the guard, its tip on the index and middle fingers
static const float finger_r[3] = { 0.0105f, 0.0090f, 0.0080f };   // [measured] m: the mesh around the three bones of a finger (mean 0.010, 0.009, 0.007)
static const float thumb_r[3] = { 0.0135f, 0.0110f, 0.0095f };    // [measured] and of the thumb (0.014, 0.011)
static const float palm_lo[3] = { -0.088f, -0.030f, -0.042f }, palm_hi[3] = { 0.0f, 0.018f, 0.047f };   // [measured] m: the palm's vertices in the T-pose
#define HAND_GRIP_X (-0.066f)   // [measured] m: the grip's centre line under the palm, its far side just short of the knuckles' row (-0.094) less a finger's radius
#define HAND_GRIP_Y (-0.029f - KUNAI_GRIP_T * KUNAI_L * VIEW_KNIFE_SCALE)  // [measured] the grip on the palm's surface (-0.030 less the grip's half thickness, 1 mm pressed in)
#define HAND_GRIP_Z 0.003f      // [measured] the middle of the palm's width
#define HAND_GRIP_FWD 40.0f     // [measured] degrees: the grip axis from across the palm toward the fingers at the thumb's side. With the wrist's 20 + 35 degrees to the sides the blade
                                // stands 15 to 70 degrees off the forearm's line: the reference's swipe left to right has it nearly in line, its backhand nearly square
#define HAND_GRIP_REV 195.0f    // [measured] the ice-pick grip: the blade out at the pinky's side, 75 degrees off the forearm (the reference's charge and stab hold it square)
#define HAND_FACE_Y (-0.060f)   // [chosen] m: the point under the grip the thumb's pad faces
#define HAND_CONTACT 0.001f     // [chosen] m a finger's skin gives on the knife
#define PALM_HOLLOW_Y (-0.020f)  // [measured] the palm's surface under the knuckles, where the finger tips of a fist land (the heel's is palm_lo's -0.030)
#define VIEW_EYE_Y 1.651f     // [from the bake] m: the eye joints of the T-pose in the model, where the view's eye sits
#define VIEW_EYE_Z 0.053f
#define VIEW_TANV 0.47f       // [chosen] tan of half the height of the view model's field: 80 degrees wide at 16:9, Cyberpunk's default
#define VIEW_ASPECT (16.0f / 9.0f) // the frame the keys' screen places were read from
#define VIEW_FWD 0.20f        // [chosen] m the shoulders sit ahead of the T-pose's: the reference's hands are 0.4 to 0.66 m out, the arm is 0.56 m
#ifndef VIEW_KNIFE_SCALE     // view_check builds may pass another to measure
#define VIEW_KNIFE_SCALE 1.0f // [chosen] the view model's knife is the mesh's size (0.326 m). The reference's blade shows 288 px of 960 at the idle (own/rec.mp4 39.0 s): the hand's depth sets that (VK_IDLE_R)
#endif
#define VIEW_PINCH 0.07f      // [chosen] m from the grip in the palm out along the fingers to where they pinch the knife (a key's ax 1)
#define VIEW_TWIST 0.7f       // [chosen] share of the hand's turn about the forearm's line that the forearm takes: the rig has no twist joints
#define VIEW_SWAY_HZ 1.44f    // [measured] the reference's side to side sway (G34RFzc 41.45-43.42 s); up and down runs at twice this, a figure eight
#define VIEW_SWAY_X 0.0159f   // [measured] m: the knife tip's 17.8 px of a 960 px wide frame
#define VIEW_SWAY_Y 0.0050f   // [measured] m up and down at twice the sway's rate: shows as 4.1 px with W held; the reference's window has 5.6 to 6.5 px there (least squares over all of it)
// Standing still there is no sway: own/rec.mp4 38.60-39.85 s has the tip within 1.9 px side to side and nothing at 2.9 Hz.
#define VIEW_BREATH_HZ 0.5f   // [measured] own/rec.mp4 standing: the knife rises and sinks at 0.47 to 0.60 Hz (three windows)
#define VIEW_BREATH 0.0048f   // [chosen] m up and down: shows as 3.9 px, half of those windows' 5.5 to 8.0 px (the user asked for less bounce)
#define VIEW_POLE_X 0.75f      // [chosen] the side an elbow bends to, view: out from the body,
#define VIEW_POLE_Y (-0.7f)   // down
#define VIEW_POLE_Z (-0.4f)   // and back, so the forearm comes to the hand from behind it
#define VIEW_CATCH_T 0.167f   // s into the draw clip where the hand is up with the knife: where a catch ends
#define VIEW_BEND_STEPS 7        // [chosen] halvings in the search for the wrist bend that clears the knife (1/128 of the bend)
#define VIEW_YIELD_PASSES 6      // [chosen] times the left arm is moved and solved again at most
#define VIEW_YIELD_CLEAR 0.006f  // [chosen] m kept between the left arm and the knife
#define VIEW_RELEASE_BLEND 0.10f // [chosen] s over which a thrown knife leaves the view model's place and size for the game's flight
#define VIEW_SEAT_SIDE 0.057f     // [measured] m beside the palm's middle where the aim's pinch has the knife (a key's side): on edge it clears the palm's side (0.047) by its half thickness
#define VIEW_SEAT_OPEN 0.7f       // [measured] share the fingers open halfway through a cross-fade between that pinch and the fist's grip: at 0.3 closed the grip passes the index finger without cutting it (view_check)

// A key. t: s into the clip. p: the grip point in the palm, on the screen (x right, y down, both 0 to 1 of a 16:9
// frame) and m ahead of the eye: the middle of the knife's grip sits on it. d: where the blade points, view
// (right, up, forward), were it held at g degrees in the palm: 0 leaves the fist on the thumb's side across
// the forearm, 90 runs along the fingers, 180 leaves on the pinky's side. Held poses use HAND_GRIP_FWD or
// HAND_GRIP_REV (ice-pick). n: where the back of the hand faces. spin: degrees the knife is turned on from
// g in the palm without the hand (the twirl). ax: 0 the knife in the palm to 1 at the finger tips.
// curl: 0 open hand to 1 closed: the fingers go as far as the knife (or, empty, the palm) lets them. lunge: m the shoulders lean forward (the right track's moves both arms).
// flip: degrees the knife is turned over out of the palm's plane, tip toward the palm's side (180 = pointing the other way).
// shift: m the shoulders move to the right (the body turning with a swing that leaves the frame), as lunge.
// swv: degrees the elbow is swung about the line from the shoulder to the wrist, from VIEW_POLE's side (positive: in toward the body and down). The
// n and swv of every key are set by `view_check keys emit` so that the wrist stays inside its range (view_check keys lists the keys where it does not).
// A place the arm cannot reach is shown short of it (view_solve): ~/sequences/knife_refs/polish/reach.py lists such keys.
// A negative depth is that depth out of the frame: between two such keys the arm (and the knife) is not drawn.
// spread: degrees the fingers are fanned apart from each other, on top of the open hand's own splay (it closes with curl).
// side: m the knife sits toward the thumb's side of the palm's middle: about 0.05 it is out from under the fingers, beside the index finger.
// roll: degrees the knife is turned about its own length: 0 its flat to the palm, 90 on edge, its flat to the thumb's pad.
// The left hand's keys read the same with d = where its fingers point (g 90).
// pose: 0 the fingers close by curl; n: they take row n of hand_pose as it is, and the knife stays where the key has it (knife_seat does not move it).
// drop: m the knife sits further from the palm than flat on it (a pinch of the finger tips has it well off the palm).
typedef struct { float t, p[3], d[3], n[3], g, spin, ax, curl, lunge, flip, shift, swv, spread, side, roll, drop, pose; } VKey;
#ifndef VIEW_CLIP_QUAL
#define VIEW_CLIP_QUAL const   // view_check.c's probe swaps the aim's tracks and poses
#endif
// The right hand's digits where closing on the knife cannot give the grip (a pinch between two finger tips, a knife turning in them): thumb, index to
// pinky, each as the closures of digit_pose have it, in degrees.
static VIEW_CLIP_QUAL float hand_pose[][5][4] = {
  { { 0 } },
  { { 26.6f, 33.4f, -4.5f, 17.9f }, { 44.6f, 7.4f, 4.6f, -11.6f }, { 67.3f, 41.6f, 25.1f, 1.5f }, { 70.4f, 42.1f, 24.7f, -0.5f }, { 71.0f, 41.2f, 24.6f, -3.0f } },   // the hold
  { { 40.9f, 31.3f, 37.3f, 21.0f }, { 45.1f, 57.3f, 56.0f, -1.2f }, { 61.4f, 66.8f, 42.7f, -0.0f }, { 66.9f, 72.9f, 46.7f, 0.3f }, { 64.1f, 69.5f, 44.5f, 1.3f } },
  { { 39.4f, 25.6f, 29.8f, 23.7f }, { 41.5f, 49.0f, 48.6f, -0.6f }, { 57.6f, 58.4f, 37.3f, 0.1f }, { 63.0f, 64.2f, 41.0f, 0.3f }, { 60.3f, 60.9f, 38.9f, 1.2f } },
  { { 40.9f, 23.5f, 25.1f, 24.0f }, { 40.1f, 47.4f, 44.3f, 0.9f }, { 56.0f, 55.8f, 36.3f, 0.3f }, { 60.7f, 60.5f, 39.2f, 0.2f }, { 58.1f, 57.4f, 37.3f, 0.6f } },
  { { 43.9f, 22.1f, 20.5f, 23.5f }, { 39.6f, 48.3f, 41.5f, 2.3f }, { 55.2f, 54.8f, 35.7f, 0.6f }, { 58.9f, 58.2f, 37.5f, 0.1f }, { 56.3f, 55.1f, 35.8f, -0.2f } },
  { { 46.9f, 20.4f, 15.7f, 23.3f }, { 39.1f, 49.0f, 39.2f, 2.2f }, { 54.7f, 54.2f, 34.4f, 0.9f }, { 57.2f, 56.4f, 35.2f, -0.1f }, { 54.5f, 52.9f, 33.6f, -1.1f } },
  { { 46.8f, 18.2f, 11.4f, 22.7f }, { 39.8f, 49.9f, 38.0f, 1.2f }, { 54.5f, 54.1f, 33.0f, 1.0f }, { 55.6f, 55.3f, 33.2f, -0.5f }, { 52.6f, 50.8f, 31.3f, -2.0f } },
  { { 45.8f, 16.0f, 8.0f, 22.1f }, { 42.8f, 51.5f, 37.7f, 0.3f }, { 53.9f, 53.9f, 31.7f, 1.0f }, { 54.1f, 54.8f, 31.7f, -0.8f }, { 50.6f, 48.8f, 29.3f, -2.6f } },
  { { 49.8f, 15.2f, 5.5f, 20.2f }, { 47.6f, 52.7f, 37.3f, 0.4f }, { 52.4f, 53.1f, 30.8f, 1.1f }, { 52.5f, 54.8f, 30.9f, -1.0f }, { 48.4f, 47.0f, 27.7f, -2.9f } },
  { { 52.1f, 14.9f, 3.3f, 16.3f }, { 54.0f, 50.8f, 34.5f, 1.9f }, { 49.1f, 51.1f, 29.7f, 1.1f }, { 50.7f, 54.9f, 30.5f, -1.0f }, { 45.9f, 45.3f, 26.6f, -3.0f } },
  { { 51.3f, 15.0f, 1.5f, 10.8f }, { 57.8f, 45.1f, 29.5f, 4.7f }, { 46.3f, 49.8f, 29.3f, 1.2f }, { 48.7f, 54.5f, 30.0f, -0.9f }, { 43.5f, 43.9f, 25.7f, -3.0f } },
  { { 47.9f, 12.2f, -0.9f, 8.5f }, { 59.2f, 37.2f, 23.5f, 7.5f }, { 44.4f, 48.8f, 28.9f, 1.3f }, { 46.8f, 53.1f, 29.2f, -0.9f }, { 41.2f, 42.9f, 25.0f, -3.1f } },
  { { 36.0f, 8.1f, -1.7f, 9.0f }, { 61.6f, 30.4f, 18.5f, 7.5f }, { 43.8f, 46.6f, 27.3f, 1.1f }, { 45.0f, 50.7f, 27.7f, -1.0f }, { 39.1f, 42.1f, 24.3f, -3.5f } },
  { { 33.3f, 8.1f, -1.4f, 7.6f }, { 64.8f, 28.4f, 16.7f, 6.9f }, { 43.6f, 45.3f, 26.3f, 0.9f }, { 44.1f, 48.9f, 26.6f, -1.3f }, { 38.2f, 41.3f, 23.7f, -3.9f } },
  { { 30.6f, 8.1f, -1.0f, 6.2f }, { 68.0f, 26.4f, 15.0f, 6.2f }, { 43.4f, 44.0f, 25.3f, 0.7f }, { 43.1f, 47.1f, 25.6f, -1.6f }, { 37.2f, 40.6f, 23.1f, -4.3f } },
  { { 31.5f, 8.3f, -0.9f, 6.6f }, { 68.6f, 25.3f, 14.2f, 6.1f }, { 43.1f, 43.2f, 24.8f, 0.7f }, { 42.4f, 46.0f, 25.0f, -1.8f }, { 36.6f, 40.0f, 22.6f, -4.6f } },
  { { 32.5f, 8.6f, -0.9f, 7.1f }, { 69.3f, 24.2f, 13.4f, 5.9f }, { 42.9f, 42.5f, 24.3f, 0.6f }, { 41.8f, 45.0f, 24.4f, -1.9f }, { 35.9f, 39.4f, 22.2f, -4.9f } },
  { { 33.4f, 8.9f, -0.8f, 7.5f }, { 69.9f, 23.1f, 12.6f, 5.8f }, { 42.6f, 41.7f, 23.8f, 0.5f }, { 41.1f, 43.9f, 23.8f, -2.1f }, { 35.3f, 38.8f, 21.8f, -5.2f } },
  { { 34.3f, 9.2f, -0.8f, 8.0f }, { 70.6f, 22.1f, 11.8f, 5.6f }, { 42.3f, 41.0f, 23.3f, 0.4f }, { 40.4f, 42.8f, 23.2f, -2.3f }, { 34.7f, 38.2f, 21.4f, -5.5f } },
  { { 39.4f, 9.2f, -1.7f, 13.2f }, { 69.7f, 16.9f, 8.6f, 6.8f }, { 39.3f, 37.3f, 21.2f, 0.5f }, { 35.8f, 38.2f, 21.0f, -2.5f }, { 30.6f, 35.2f, 19.6f, -6.3f } },
  { { 46.2f, 12.6f, -1.2f, 14.1f }, { 69.0f, 10.8f, 4.4f, 9.8f }, { 36.1f, 33.6f, 19.3f, 0.2f }, { 30.4f, 33.3f, 18.8f, -2.6f }, { 24.8f, 31.3f, 17.5f, -6.8f } },
  { { 52.4f, 18.7f, 0.9f, 10.8f }, { 68.6f, 3.8f, -0.3f, 14.3f }, { 33.4f, 30.1f, 17.7f, -0.5f }, { 25.5f, 29.2f, 17.0f, -3.0f }, { 18.2f, 26.6f, 15.2f, -7.0f } },
  { { 50.7f, 19.6f, 1.1f, 11.9f }, { 68.6f, -1.3f, -3.3f, 18.3f }, { 31.1f, 26.8f, 16.1f, -1.0f }, { 22.0f, 26.1f, 15.6f, -3.5f }, { 11.9f, 22.3f, 13.1f, -7.8f } },
  { { 53.1f, 15.4f, -0.2f, 20.6f }, { 64.6f, -3.4f, -3.6f, 18.3f }, { 29.1f, 23.7f, 14.8f, -1.7f }, { 20.2f, 24.1f, 14.8f, -3.9f }, { 7.6f, 19.0f, 11.6f, -9.3f } },
  { { 44.9f, 20.6f, 2.4f, 17.1f }, { 59.6f, -3.2f, -3.5f, 18.0f }, { 27.2f, 21.2f, 13.8f, -1.2f }, { 20.0f, 23.2f, 14.5f, -3.6f }, { 6.9f, 17.6f, 11.0f, -10.6f } },
  { { 38.1f, 24.2f, 2.7f, 14.2f }, { 51.0f, -0.7f, -3.5f, 16.6f }, { 27.6f, 20.5f, 13.6f, -0.5f }, { 22.4f, 24.0f, 15.2f, -3.5f }, { 13.4f, 20.0f, 12.4f, -11.1f } },
  { { 32.7f, 25.5f, 1.2f, 16.5f }, { 39.5f, 7.4f, -0.4f, 15.4f }, { 30.4f, 21.4f, 13.8f, 0.4f }, { 26.6f, 26.1f, 16.4f, -3.1f }, { 22.0f, 23.5f, 14.3f, -9.8f } },
  { { 29.6f, 29.1f, 1.4f, 17.5f }, { 31.4f, 22.6f, 11.3f, 11.5f }, { 33.5f, 22.3f, 14.2f, 1.1f }, { 31.2f, 28.1f, 17.6f, -2.5f }, { 29.6f, 26.2f, 15.8f, -8.1f } },
  { { 28.9f, 29.8f, 1.7f, 19.2f }, { 31.3f, 37.1f, 25.6f, 5.8f }, { 37.1f, 23.5f, 14.9f, 1.8f }, { 36.3f, 29.8f, 18.8f, -1.9f }, { 35.9f, 28.2f, 17.0f, -6.0f } },
  { { 27.5f, 29.7f, 1.7f, 19.4f }, { 35.5f, 37.9f, 29.8f, 0.6f }, { 41.1f, 25.4f, 16.2f, 2.5f }, { 42.7f, 31.8f, 20.0f, -1.2f }, { 42.3f, 30.2f, 18.1f, -4.4f } },
  { { 27.2f, 30.3f, 1.0f, 19.7f }, { 39.7f, 27.0f, 22.4f, -4.3f }, { 45.8f, 28.3f, 18.1f, 2.8f }, { 49.6f, 33.9f, 21.2f, -0.7f }, { 48.7f, 32.5f, 19.4f, -3.5f } },
  { { 26.8f, 31.6f, -0.4f, 20.9f }, { 43.1f, 13.7f, 10.7f, -9.2f }, { 51.1f, 32.0f, 20.2f, 2.8f }, { 55.6f, 35.9f, 22.2f, -0.3f }, { 54.8f, 35.0f, 20.9f, -3.0f } },
  { { 25.2f, 32.3f, -1.9f, 22.1f }, { 44.6f, 7.4f, 4.6f, -11.6f }, { 57.0f, 36.0f, 22.4f, 2.2f }, { 61.3f, 38.1f, 23.2f, -0.2f }, { 60.7f, 37.7f, 22.4f, -3.0f } },
  { { 24.7f, 32.4f, -3.2f, 21.2f }, { 44.6f, 7.4f, 4.6f, -11.6f }, { 62.3f, 39.2f, 24.0f, 1.7f }, { 65.9f, 40.2f, 24.0f, -0.4f }, { 65.8f, 39.7f, 23.7f, -3.1f } },
  { { 25.4f, 32.9f, -3.9f, 19.6f }, { 44.6f, 7.4f, 4.6f, -11.6f }, { 65.7f, 40.9f, 24.8f, 1.5f }, { 68.9f, 41.4f, 24.5f, -0.5f }, { 69.2f, 40.8f, 24.3f, -3.1f } },
  { { 26.3f, 33.2f, -4.4f, 18.4f }, { 44.6f, 7.4f, 4.6f, -11.6f }, { 67.1f, 41.5f, 25.0f, 1.5f }, { 70.2f, 42.0f, 24.7f, -0.5f }, { 70.7f, 41.1f, 24.6f, -3.0f } },
  { { 26.6f, 33.4f, -4.5f, 17.9f }, { 44.6f, 7.4f, 4.6f, -11.6f }, { 67.3f, 41.6f, 25.1f, 1.5f }, { 70.4f, 42.1f, 24.7f, -0.5f }, { 71.0f, 41.2f, 24.6f, -3.0f } },
  { { 26.6f, 33.4f, -4.5f, 17.9f }, { 44.6f, 7.4f, 4.6f, -11.6f }, { 67.3f, 41.6f, 25.1f, 1.5f }, { 70.4f, 42.1f, 24.7f, -0.5f }, { 71.0f, 41.2f, 24.6f, -3.0f } },
  { { 26.6f, 33.4f, -4.5f, 17.9f }, { 44.6f, 7.4f, 4.6f, -11.6f }, { 67.3f, 41.6f, 25.1f, 1.5f }, { 70.4f, 42.1f, 24.7f, -0.5f }, { 71.0f, 41.2f, 24.6f, -3.0f } },
  { { 26.6f, 33.4f, -4.5f, 17.9f }, { 44.6f, 7.4f, 4.6f, -11.6f }, { 67.3f, 41.6f, 25.1f, 1.5f }, { 70.4f, 42.1f, 24.7f, -0.5f }, { 71.0f, 41.2f, 24.6f, -3.0f } },
};
// The idle's pose (own/rec.mp4 38.60-39.85 s, G34RFzc 41.5 s): the right fist low at the centre, the blade level and pointing left across the lower
// third; the open left hand close to the eye in front of the right wrist, back to the camera, fingers fanned up and to the right.
// Every clip that starts or ends in the idle uses these, so no clip pops into it. [measured] ~/sequences/knife_refs/idle/NOTES.md, pass 1; the right fist 0.40 m out
// (was 0.44) with the knife at the mesh's size: the blade shows 287 px of 960 (reference 288, own/rec.mp4 39.0 s), tip (128, 437), heel (415, 426).
#define VK_IDLE_R { 0.488f, 0.785f, 0.40f }, { -1.0f, -0.037f, 0.0f }, { 0.00f, 0.75f, -0.65f }, HAND_GRIP_FWD   // p, d, n, g of the right key
#define VK_IDLE_L { 0.590f, 1.027f, 0.265f }, { 0.70f, 0.70f, 0.10f }, { -0.12f, 0.41f, -0.90f }, 90, 0, 0.0f, 0.05f, 0.0f, 0, 0.0f, -45, 8.0f   // the left key after its time
static const VKey vk_idle_r[] = {
  { 0.000f, VK_IDLE_R, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
};
static const VKey vk_idle_l[] = {
  { 0.000f, VK_IDLE_L },
};
// Draw (rec 2.23 s; a catch ends at VIEW_CATCH_T of it): the hand comes up from the lower right with the knife in
// its grip, tip up, holds it at the centre, turns over into the idle; the left hand comes in last.
static const VKey vk_draw_r[] = {
  { 0.000f, { 0.95f, 1.4f, -0.4f }, { 0.35f, 0.95f, 0.1f }, { 0.74f, -0.21f, -0.64f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 10 },
  { 0.033f, { 0.9f, 0.95f, 0.42f }, { 0.35f, 0.95f, 0.1f }, { 0.89f, -0.29f, -0.34f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.050f, { 0.92f, 0.8f, 0.42f }, { 0.15f, 1.0f, 0.1f }, { 0.96f, -0.12f, -0.24f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.083f, { 0.8f, 0.7f, 0.4f }, { 0.05f, 1.0f, 0.1f }, { 0.99f, -0.06f, 0.12f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.117f, { 0.66f, 0.66f, 0.38f }, { -0.05f, 1.0f, 0.15f }, { 0.89f, -0.02f, 0.46f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.167f, { 0.59f, 0.64f, 0.38f }, { -0.1f, 1.0f, 0.15f }, { 0.82f, -0.00f, 0.58f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.250f, { 0.57f, 0.62f, 0.4f }, { -0.25f, 0.95f, 0.15f }, { 0.53f, 0.00f, 0.85f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 10 },
  { 0.300f, { 0.56f, 0.64f, 0.44f }, { -0.6f, 0.75f, 0.1f }, { 0.57f, 0.35f, 0.75f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.350f, { 0.55f, 0.7f, 0.48f }, { -0.9f, 0.35f, 0.05f }, { 0.18f, 0.57f, -0.80f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.417f, VK_IDLE_R, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.500f, VK_IDLE_R, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
};
static const VKey vk_draw_l[] = {
  { 0.000f, { 0.45f, 1.75f, -0.34f }, { 0.82f, 0.57f, -0.05f }, { -0.41f, 0.53f, -0.74f }, 90, 0, 0.0f, 0.0f, 0.0f, 0, 0.0f, -10 },
  { 0.380f, { 0.45f, 1.75f, -0.34f }, { 0.82f, 0.57f, -0.05f }, { -0.41f, 0.53f, -0.74f }, 90, 0, 0.0f, 0.0f, 0.0f, 0, 0.0f, -10 },
  { 0.500f, VK_IDLE_L },
};
// Holster (rec 0.95 s): the left hand drops, the right carries the knife to the right, the blade swings up, out at the bottom right.
static const VKey vk_holster_r[] = {
  { 0.000f, VK_IDLE_R, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.050f, { 0.57f, 0.79f, 0.5f }, { -1.0f, -0.45f, 0.05f }, { 0.00f, 0.75f, -0.65f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.100f, { 0.8f, 0.66f, 0.5f }, { -1.0f, 0.1f, 0.05f }, { 0.00f, 0.48f, -0.88f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.133f, { 0.93f, 0.62f, 0.48f }, { -0.6f, 0.8f, 0.1f }, { 0.39f, 0.40f, -0.83f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.167f, { 1.0f, 0.8f, 0.45f }, { -0.1f, 1.0f, 0.1f }, { 0.78f, 0.14f, -0.62f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.220f, { 1.0f, 1.6f, -0.45f }, { -0.1f, 1.0f, 0.1f }, { 0.78f, 0.14f, -0.61f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 50 },
};
static const VKey vk_holster_l[] = {
  { 0.000f, VK_IDLE_L },
  { 0.100f, { 0.45f, 1.75f, -0.34f }, { 0.82f, 0.57f, -0.05f }, { -0.41f, 0.53f, -0.74f }, 90, 0, 0.0f, 0.0f, 0.0f, 0, 0.0f, -10 },
};
// Swipe left to right (rec 37.82 s): the hands dip out at the lower left, the right forearm comes back in low and
// close, crosses at mid height with the blade trailing to the left, out at the right; both hands rise from the bottom.
static const VKey vk_swipe_lr_r[] = {
  { 0.000f, VK_IDLE_R, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.050f, { 0.45f, 0.95f, 0.45f }, { -1.0f, -0.3f, 0.0f }, { -0.23f, 0.76f, -0.60f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.100f, { 0.1f, 1.3f, 0.36f }, { -1.0f, 0.0f, 0.2f }, { 0.02f, 1.00f, 0.08f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.150f, { 0.12f, 1.0f, 0.28f }, { -1.0f, 0.05f, 0.1f }, { -0.05f, 0.61f, -0.79f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, -60 },
  { 0.183f, { 0.37f, 0.6f, 0.3f }, { -1.0f, 0.05f, 0.1f }, { -0.05f, 0.63f, -0.78f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 20 },
  { 0.200f, { 0.45f, 0.53f, 0.33f }, { -1.0f, 0.1f, 0.15f }, { -0.11f, 0.33f, -0.94f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 20 },
  { 0.217f, { 0.6f, 0.5f, 0.36f }, { -0.95f, 0.2f, 0.25f }, { -0.21f, 0.20f, -0.96f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 30 },
  { 0.250f, { 0.78f, 0.5f, 0.38f }, { -0.95f, 0.15f, 0.3f }, { -0.02f, 0.87f, -0.49f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.267f, { 0.95f, 0.5f, 0.38f }, { -0.9f, 0.1f, 0.4f }, { 0.10f, 0.80f, -0.60f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.300f, { 1.35f, 0.52f, 0.32f }, { -0.9f, 0.1f, 0.4f }, { -0.40f, 0.06f, -0.91f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, -10 },
  { 0.340f, { 1.7f, 0.7f, 0.32f }, { -0.9f, 0.1f, 0.4f }, { -0.23f, 0.68f, -0.69f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.400f, { 1.5f, 1.5f, -0.4f }, { -1.0f, -0.05f, 0.05f }, { -0.04f, 0.97f, 0.24f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.1f, -40 },
  { 0.467f, { 0.7f, 1.12f, -0.45f }, { -1.0f, -0.05f, 0.05f }, { 0.00f, 0.75f, -0.65f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.567f, { 0.6f, 0.9f, 0.5f }, { -1.0f, -0.05f, 0.05f }, { 0.00f, 0.75f, -0.65f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.717f, VK_IDLE_R, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
};
static const VKey vk_swipe_lr_l[] = {
  { 0.000f, VK_IDLE_L },
  { 0.100f, { 0.45f, 1.75f, -0.34f }, { 0.82f, 0.57f, -0.05f }, { -0.41f, 0.53f, -0.74f }, 90, 0, 0.0f, 0.0f, 0.0f, 0, 0.0f, -10 },
  { 0.467f, { 0.5f, 1.3f, -0.34f }, { 0.82f, 0.57f, -0.05f }, { -0.41f, 0.53f, -0.74f }, 90, 0, 0.0f, 0.0f, 0.0f, 0, 0.0f, -10 },
  { 0.717f, VK_IDLE_L },
};
// Swipe right to left (rec 6.18 s): the hands vanish at once, the right fist comes in at the right edge backhand,
// the blade pointing right, crosses at mid height, out at the left.
static const VKey vk_swipe_rl_r[] = {
  { 0.000f, VK_IDLE_R, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.033f, { 0.8f, 1.5f, -0.45f }, { -1.0f, -0.05f, 0.05f }, { 0.00f, 0.75f, -0.65f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.110f, { 1.45f, 1.45f, -0.36f }, { 0.8f, 0.3f, 0.5f }, { -0.57f, 0.63f, 0.53f }, HAND_GRIP_REV, 0, 0.0f, 1.0f, 0.0f, 0, 0.15f, -80 },
  { 0.140f, { 1.35f, 1.0f, 0.34f }, { 0.8f, 0.3f, 0.5f }, { -0.15f, 0.94f, -0.32f }, HAND_GRIP_REV, 0, 0.0f, 1.0f, 0.0f, 0, 0.1f, -20 },
  { 0.175f, { 0.95f, 0.8f, 0.34f }, { 0.8f, 0.3f, 0.5f }, { -0.05f, 0.89f, -0.46f }, HAND_GRIP_REV, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.195f, { 0.61f, 0.78f, 0.34f }, { 0.8f, 0.3f, 0.5f }, { 0.40f, 0.30f, -0.87f }, HAND_GRIP_REV, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.217f, { 0.44f, 0.52f, 0.36f }, { 0.8f, 0.3f, 0.5f }, { 0.42f, 0.31f, -0.85f }, HAND_GRIP_REV, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.233f, { 0.38f, 0.5f, 0.36f }, { 0.8f, 0.3f, 0.5f }, { 0.42f, 0.31f, -0.85f }, HAND_GRIP_REV, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.250f, { 0.36f, 0.5f, 0.36f }, { 0.8f, 0.3f, 0.5f }, { 0.40f, 0.30f, -0.87f }, HAND_GRIP_REV, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.267f, { 0.22f, 0.55f, 0.34f }, { 0.8f, 0.3f, 0.5f }, { 0.40f, 0.30f, -0.87f }, HAND_GRIP_REV, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.283f, { -0.15f, 0.62f, 0.32f }, { 0.8f, 0.3f, 0.5f }, { 0.38f, 0.38f, -0.84f }, HAND_GRIP_REV, 0, 0.0f, 1.0f, 0.0f, 0, -0.1f, -40 },
  { 0.300f, { -0.9f, 0.7f, 0.3f }, { 0.8f, 0.3f, 0.5f }, { 0.30f, 0.53f, -0.79f }, HAND_GRIP_REV, 0, 0.0f, 1.0f, 0.0f, 0, -0.45f, -50 },
  { 0.333f, { -1.6f, 0.9f, -0.3f }, { 0.8f, 0.3f, 0.5f }, { 0.16f, 0.72f, -0.68f }, HAND_GRIP_REV, 0, 0.0f, 1.0f, 0.0f, 0, -0.75f, -50 },
  { 0.400f, { -1.6f, 1.6f, -0.3f }, { -1.0f, -0.05f, 0.05f }, { -0.05f, 1.00f, 0.07f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, -0.75f, -10 },
  { 0.533f, { 0.7f, 1.12f, -0.45f }, { -1.0f, -0.05f, 0.05f }, { 0.00f, 0.75f, -0.65f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.620f, { 0.6f, 0.9f, 0.5f }, { -1.0f, -0.05f, 0.05f }, { 0.00f, 0.75f, -0.65f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.750f, VK_IDLE_R, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
};
static const VKey vk_swipe_rl_l[] = {
  { 0.000f, VK_IDLE_L },
  { 0.033f, { 0.45f, 1.75f, -0.34f }, { 0.82f, 0.57f, -0.05f }, { -0.41f, 0.53f, -0.74f }, 90, 0, 0.0f, 0.0f, 0.0f, 0, 0.0f, -10 },
  { 0.533f, { 0.5f, 1.3f, -0.34f }, { 0.82f, 0.57f, -0.05f }, { -0.41f, 0.53f, -0.74f }, 90, 0, 0.0f, 0.0f, 0.0f, 0, 0.0f, -10 },
  { 0.750f, VK_IDLE_L },
};
// Swipe up (rec 54.33 s): the hands vanish, the right forearm comes in low at the left and rises to the upper right, the blade trailing down and left.
static const VKey vk_swipe_up_r[] = {
  { 0.000f, VK_IDLE_R, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.033f, { 0.6f, 1.45f, -0.45f }, { -1.0f, -0.05f, 0.05f }, { -0.07f, 0.75f, -0.65f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.050f, { -0.2f, 1.4f, -0.24f }, { -0.85f, -0.45f, 0.3f }, { -0.31f, -0.06f, -0.95f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 80 },
  { 0.060f, { 0.0f, 1.0f, 0.24f }, { -0.85f, -0.45f, 0.3f }, { -0.30f, -0.06f, -0.95f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 80 },
  { 0.075f, { 0.2f, 0.68f, 0.24f }, { -0.85f, -0.45f, 0.3f }, { -0.38f, 0.10f, -0.92f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 60 },
  { 0.092f, { 0.45f, 0.45f, 0.28f }, { -0.85f, -0.45f, 0.3f }, { -0.25f, -0.13f, -0.91f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.108f, { 0.62f, 0.35f, 0.3f }, { -0.85f, -0.45f, 0.3f }, { -0.25f, -0.13f, -0.91f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.125f, { 0.8f, 0.3f, 0.32f }, { -0.85f, -0.45f, 0.3f }, { -0.25f, -0.13f, -0.91f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.142f, { 0.92f, 0.26f, 0.32f }, { -0.85f, -0.45f, 0.3f }, { 0.00f, -0.56f, -0.83f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.158f, { 1.02f, 0.22f, 0.32f }, { -0.85f, -0.45f, 0.3f }, { -0.09f, -0.43f, -0.90f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, -20 },
  { 0.190f, { 1.28f, 0.1f, 0.34f }, { -0.85f, -0.45f, 0.3f }, { -0.50f, 0.46f, -0.73f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.1f, -20 },
  { 0.230f, { 1.6f, -0.15f, 0.34f }, { -0.85f, -0.45f, 0.3f }, { -0.48f, 0.39f, -0.78f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.25f, -10 },
  { 0.280f, { 2.0f, -0.3f, -0.34f }, { -0.85f, -0.45f, 0.3f }, { -0.50f, 0.46f, -0.73f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.5f, -10 },
  { 0.360f, { 2.0f, 1.6f, -0.4f }, { -1.0f, -0.05f, 0.05f }, { -0.02f, 0.87f, 0.49f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.4f, -40 },
  { 0.500f, { 0.7f, 1.12f, -0.45f }, { -1.0f, -0.05f, 0.05f }, { 0.00f, 0.75f, -0.65f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.580f, { 0.6f, 0.9f, 0.5f }, { -1.0f, -0.05f, 0.05f }, { 0.00f, 0.75f, -0.65f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.700f, VK_IDLE_R, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
};
static const VKey vk_swipe_up_l[] = {
  { 0.000f, VK_IDLE_L },
  { 0.033f, { 0.45f, 1.75f, -0.34f }, { 0.82f, 0.57f, -0.05f }, { -0.41f, 0.53f, -0.74f }, 90, 0, 0.0f, 0.0f, 0.0f, 0, 0.0f, -10 },
  { 0.500f, { 0.5f, 1.3f, -0.34f }, { 0.82f, 0.57f, -0.05f }, { -0.41f, 0.53f, -0.74f }, 90, 0, 0.0f, 0.0f, 0.0f, 0, 0.0f, -10 },
  { 0.700f, VK_IDLE_L },
};
// Charge (rec 12.85 s): the hands drop out, the right comes back in at the right edge and ends up high and close
// in an ice-pick grip, the blade down and left; the left fist rises low at the left. Holds.
static const VKey vk_charge_r[] = {
  { 0.000f, VK_IDLE_R, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.085f, { 0.85f, 1.35f, -0.45f }, { -1.0f, -0.05f, 0.05f }, { -0.07f, 0.48f, -0.87f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.100f, { 0.95f, 1.35f, -0.45f }, { -0.9f, 0.3f, 0.2f }, { -0.37f, -0.86f, -0.35f }, HAND_GRIP_REV, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 70 },
  { 0.170f, { 1.15f, 0.8f, 0.38f }, { -0.9f, 0.3f, 0.2f }, { -0.23f, -0.91f, 0.34f }, HAND_GRIP_REV, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 80 },
  { 0.210f, { 0.98f, 0.45f, 0.38f }, { -0.7f, -0.6f, 0.35f }, { 0.68f, -0.73f, 0.11f }, HAND_GRIP_REV, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 30 },
  { 0.250f, { 0.83f, 0.22f, 0.36f }, { -0.25f, -0.8f, 0.55f }, { 0.93f, -0.35f, -0.08f }, HAND_GRIP_REV, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
};
static const VKey vk_charge_l[] = {
  { 0.000f, VK_IDLE_L },
  { 0.080f, { 0.45f, 1.75f, -0.34f }, { 0.82f, 0.57f, -0.05f }, { -0.41f, 0.53f, -0.74f }, 90, 0, 0.0f, 0.0f, 0.0f, 0, 0.0f, -10 },
  { 0.150f, { 0.12f, 1.3f, 0.26f }, { 0.3f, 0.9f, 0.3f }, { -0.30f, -0.20f, -0.93f }, 90, 0, 0.0f, 1.3f, 0.0f, 0, 0.0f, 0 },
  { 0.250f, { 0.23f, 0.8f, 0.26f }, { 0.3f, 0.9f, 0.3f }, { -0.86f, 0.39f, -0.32f }, 90, 0, 0.0f, 1.3f, 0.0f, 0, 0.0f, 0 },
};
// Stab (rec 13.95 s) and the twirl after it (rec 14.87 and 19.40 s): the left hand opens and sweeps forward across
// the bottom; the right arm goes out at the top right, comes back in and reaches the centre at full stretch
// (0.18 to 0.32 s), pulls back out. 0.92 s: both hands rise, the knife in the ice-pick grip; the fingers open and
// it turns half round under them, blade past the finger tips, into the idle's grip.
static const VKey vk_stab_r[] = {
  { 0.000f, { 0.83f, 0.22f, 0.36f }, { -0.25f, -0.8f, 0.55f }, { 0.93f, -0.35f, -0.08f }, HAND_GRIP_REV, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.040f, { 1.3f, -0.1f, 0.34f }, { -0.25f, -0.8f, 0.55f }, { 0.68f, -0.55f, -0.49f }, HAND_GRIP_REV, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 10 },
  { 0.117f, { 1.35f, -0.2f, -0.32f }, { -0.25f, -0.8f, 0.55f }, { 0.68f, -0.55f, -0.49f }, HAND_GRIP_REV, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 10 },
  { 0.150f, { 1.02f, 0.02f, 0.34f }, { -0.25f, -0.7f, 0.65f }, { 0.92f, -0.39f, -0.07f }, HAND_GRIP_REV, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 40 },
  { 0.167f, { 0.65f, 0.3f, 0.42f }, { -0.25f, -0.5f, 0.83f }, { 0.86f, -0.51f, -0.05f }, HAND_GRIP_REV, 0, 0.0f, 1.0f, 0.06f, 0, 0.0f, 60 },
  { 0.183f, { 0.52f, 0.42f, 0.48f }, { -0.25f, -0.5f, 0.83f }, { 0.96f, -0.24f, 0.14f }, HAND_GRIP_REV, 0, 0.0f, 1.0f, 0.1f, 0, 0.0f, 30 },
  { 0.317f, { 0.54f, 0.44f, 0.48f }, { -0.25f, -0.5f, 0.83f }, { 0.94f, -0.31f, 0.10f }, HAND_GRIP_REV, 0, 0.0f, 1.0f, 0.1f, 0, 0.0f, 50 },
  { 0.333f, { 0.72f, 0.38f, 0.42f }, { -0.25f, -0.5f, 0.83f }, { 0.86f, -0.51f, -0.05f }, HAND_GRIP_REV, 0, 0.0f, 1.0f, 0.05f, 0, 0.0f, 40 },
  { 0.350f, { 0.72f, 0.45f, 0.36f }, { -0.25f, -0.5f, 0.83f }, { 0.86f, -0.51f, -0.05f }, HAND_GRIP_REV, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 40 },
  { 0.367f, { 0.8f, 0.3f, 0.3f }, { -0.25f, -0.5f, 0.83f }, { 0.96f, -0.24f, 0.15f }, HAND_GRIP_REV, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 60 },
  { 0.400f, { 1.2f, -0.1f, 0.28f }, { -0.25f, -0.5f, 0.83f }, { 0.86f, -0.51f, -0.05f }, HAND_GRIP_REV, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 50 },
  { 0.550f, { 1.6f, 0.8f, -0.35f }, { -0.25f, -0.5f, 0.83f }, { 0.12f, -0.87f, -0.49f }, HAND_GRIP_REV, 0, 0.0f, 1.0f, 0.0f, 0, 0.1f, 30 },
  { 0.750f, { 0.8f, 1.5f, -0.45f }, { -1.0f, -0.05f, 0.05f }, { 0.00f, 0.75f, -0.65f }, HAND_GRIP_FWD, 180, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.880f, { 0.72f, 1.12f, -0.45f }, { -1.0f, -0.05f, 0.05f }, { 0.00f, 0.75f, -0.65f }, HAND_GRIP_FWD, 180, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.950f, { 0.64f, 0.95f, 0.5f }, { -1.0f, -0.05f, 0.05f }, { 0.00f, 0.75f, -0.65f }, HAND_GRIP_FWD, 180, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 1.037f, { 0.56f, 0.8f, 0.5f }, { -1.0f, -0.05f, 0.05f }, { 0.00f, 0.75f, -0.65f }, HAND_GRIP_FWD, 180, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 1.070f, { 0.55f, 0.78f, 0.5f }, { -1.0f, -0.05f, 0.05f }, { 0.00f, 0.75f, -0.65f }, HAND_GRIP_FWD, 180, 0.0f, 0.3f, 0.0f, 0, 0.0f, 0 },
  { 1.120f, VK_IDLE_R, 120, 0.0f, 0.2f, 0.0f, 0, 0.0f, 0 },
  { 1.170f, VK_IDLE_R, 60, 0.0f, 0.2f, 0.0f, 0, 0.0f, 0 },
  { 1.220f, VK_IDLE_R, 0, 0.0f, 0.3f, 0.0f, 0, 0.0f, 0 },
  { 1.270f, VK_IDLE_R, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 1.320f, VK_IDLE_R, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
};
static const VKey vk_stab_l[] = {
  { 0.000f, { 0.23f, 0.8f, 0.26f }, { 0.3f, 0.9f, 0.3f }, { -0.86f, 0.39f, -0.32f }, 90, 0, 0.0f, 1.3f, 0.0f, 0, 0.0f, 0 },
  { 0.017f, { 0.3f, 0.78f, 0.28f }, { 0.8f, 0.5f, 0.25f }, { -0.30f, 0.50f, -0.80f }, 90, 0, 0.0f, 0.3f, 0.0f, 0, 0.0f, 0 },
  { 0.033f, { 0.45f, 0.66f, 0.3f }, { 0.9f, 0.35f, 0.25f }, { -0.20f, 0.50f, -0.85f }, 90, 0, 0.0f, 0.0f, 0.0f, 0, 0.0f, 0 },
  { 0.050f, { 0.6f, 0.52f, 0.32f }, { 0.9f, 0.35f, 0.25f }, { -0.10f, 0.50f, -0.85f }, 90, 0, 0.0f, 0.0f, 0.0f, 0, 0.0f, 0 },
  { 0.067f, { 0.72f, 0.42f, 0.34f }, { 0.9f, 0.35f, 0.25f }, { -0.10f, 0.50f, -0.85f }, 90, 0, 0.0f, 0.0f, 0.0f, 0, 0.0f, 0 },
  { 0.083f, { 0.76f, 0.4f, 0.34f }, { 0.9f, 0.35f, 0.25f }, { -0.10f, 0.50f, -0.85f }, 90, 0, 0.0f, 0.0f, 0.0f, 0, 0.0f, 0 },
  { 0.100f, { 0.35f, 0.8f, 0.3f }, { 0.7f, 0.6f, 0.3f }, { -0.10f, 0.50f, -0.85f }, 90, 0, 0.0f, 0.0f, 0.0f, 0, 0.0f, 0 },
  { 0.133f, { 0.05f, 1.7f, -0.28f }, { 0.7f, 0.6f, 0.3f }, { -0.02f, 0.47f, -0.88f }, 90, 0, 0.0f, 0.0f, 0.0f, 0, 0.0f, 0 },
  { 0.920f, { 0.5f, 1.3f, -0.34f }, { 0.82f, 0.57f, -0.05f }, { -0.41f, 0.53f, -0.74f }, 90, 0, 0.0f, 0.0f, 0.0f, 0, 0.0f, -10 },
  { 1.050f, VK_IDLE_L },
};
// Aim (~/sequences/knife_refs/own/aim_soma/NOTES.md). The right hand from recordings/knife/aim2_ref.mp4, frame f at (f - 1) / 60 s, solved as one path (p2_raise.py), its
// grip from frame 33 on by p4_margin.py and p4_apply.py, and written here by p2_emit.py: the hand's joints on the marks of own/aim_marks3.json, the knife on its tip and pommel. The keys between frames 13 and 15 keep the knife's
// turn straight: its three angles are mixed one by one, and near a flip of 70 degrees that alone swings the blade into the forearm.
// Out of the fist behind the left palm; the knife makes one clockwise turn in front of the opened hand while the hand rolls palm out and back; it settles as a pen is held.
// The hold: the thumb straight along the handle's lower left edge, the index finger almost straight across the upper right one, the ring in the hollow of the palm.
// It is the first key of the throw and of the cancel. The left: one key per frame of own/rec.mp4 from 20.58 s (AimLoop.md).
#define VK_AIM_R { 0.8112f, 0.4640f, 0.3922f }, { -0.474f, 0.840f, 0.263f }, { 0.001f, 0.299f, -0.954f }, -277.8f   // p, d, n, g of the right key
#define VK_AIM_GRIP 0, 0.718f, 1.0f, 0.000f, 14.2f, 0.000f, -22, 0.0f, 0.0243f, -14.7f, 0.0219f, 1   // and the rest: the knife between the thumb and the index finger, the digits in row 1 of hand_pose
#define VK_AIM_L { 0.2222f, 0.8534f, 0.473f }, { 0.646f, 0.742f, 0.182f }, { 0.241f, 0.028f, -0.970f }, 90, 0, 0.00f, 0.00f, 0.000f, 0, 0.000f, 0, 0.4f   // the left key after its time
static const VKey vk_aim_r[] = {
  { 0.000f, VK_IDLE_R, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.0167f, { 0.4952f, 0.7750f, 0.4005f }, { -1.000f, -0.030f, -0.001f }, { -0.016f, 0.585f, -0.811f }, 40.4f, 0, 0.000f, 1.0f, 0.000f, -0.1f, 0.000f, 0, 0.0f, -0.0000f, -1.5f, 0.0001f, 2 },
  { 0.0333f, { 0.5043f, 0.7617f, 0.4019f }, { -1.000f, 0.003f, -0.002f }, { 0.003f, 0.517f, -0.856f }, 42.1f, 0, 0.020f, 1.0f, 0.000f, 1.3f, 0.000f, 0, 0.0f, 0.0011f, -2.2f, 0.0019f, 3 },
  { 0.0500f, { 0.5174f, 0.7499f, 0.4043f }, { -0.996f, 0.090f, -0.003f }, { 0.051f, 0.544f, -0.838f }, 44.3f, 0, 0.081f, 1.0f, 0.000f, 5.5f, 0.000f, -0, 0.0f, 0.0049f, -2.6f, 0.0069f, 4 },
  { 0.0667f, { 0.5371f, 0.7367f, 0.4083f }, { -0.970f, 0.243f, 0.018f }, { 0.141f, 0.621f, -0.771f }, 47.4f, 0, 0.158f, 1.0f, 0.000f, 9.8f, 0.000f, -1, 0.0f, 0.0107f, -4.6f, 0.0130f, 5 },
  { 0.0833f, { 0.5659f, 0.7198f, 0.4137f }, { -0.892f, 0.445f, 0.075f }, { 0.288f, 0.689f, -0.665f }, 50.6f, 0, 0.231f, 1.0f, 0.000f, 11.2f, 0.000f, -3, 0.0f, 0.0185f, -9.6f, 0.0183f, 6 },
  { 0.1000f, { 0.6070f, 0.6973f, 0.4191f }, { -0.703f, 0.682f, 0.204f }, { 0.503f, 0.679f, -0.534f }, 58.2f, 0, 0.299f, 1.0f, 0.000f, 12.2f, 0.000f, -4, 0.0f, 0.0269f, -19.6f, 0.0231f, 7 },
  { 0.1167f, { 0.6502f, 0.6660f, 0.4251f }, { -0.375f, 0.820f, 0.433f }, { 0.709f, 0.554f, -0.436f }, 71.2f, 0, 0.360f, 1.0f, 0.000f, 3.0f, 0.000f, -6, 0.0f, 0.0326f, -32.5f, 0.0272f, 8 },
  { 0.1333f, { 0.6754f, 0.6355f, 0.4317f }, { -0.188f, 0.841f, 0.507f }, { 0.850f, 0.398f, -0.345f }, 72.6f, 0, 0.413f, 1.0f, 0.000f, 1.2f, 0.000f, -7, 0.0f, 0.0348f, -45.6f, 0.0303f, 9 },
  { 0.1500f, { 0.6934f, 0.5980f, 0.4363f }, { -0.091f, 0.863f, 0.496f }, { 0.928f, 0.254f, -0.271f }, 69.0f, 0, 0.463f, 1.0f, 0.000f, 0.4f, 0.000f, -7, 0.0f, 0.0356f, -62.2f, 0.0339f, 10 },
  { 0.1667f, { 0.7032f, 0.5568f, 0.4404f }, { -0.042f, 0.888f, 0.458f }, { 0.971f, 0.143f, -0.189f }, 67.1f, 0, 0.511f, 1.0f, 0.000f, -1.6f, 0.000f, -7, 0.0f, 0.0362f, -80.8f, 0.0402f, 11 },
  { 0.1833f, { 0.7035f, 0.5177f, 0.4446f }, { -0.060f, 0.932f, 0.357f }, { 0.994f, 0.088f, -0.063f }, 62.8f, 0, 0.563f, 1.0f, 0.000f, -17.4f, 0.000f, -7, 0.0f, 0.0349f, -100.0f, 0.0504f, 12 },
  { 0.2000f, { 0.6835f, 0.4895f, 0.4509f }, { -0.006f, 0.983f, -0.184f }, { 0.993f, 0.028f, 0.114f }, 32.6f, 0, 0.606f, 1.0f, 0.000f, -51.4f, 0.000f, -7, 0.0f, 0.0311f, -131.5f, 0.0631f, 13 },
  { 0.2083f, { 0.6662f, 0.4789f, 0.4556f }, { 0.154f, 0.671f, -0.726f }, { 0.977f, 0.008f, 0.214f }, -3.9f, 0, 0.617f, 1.0f, 0.000f, -59.2f, 0.000f, -7, 0.0f, 0.0291f, -163.1f, 0.0661f, 14 },
  { 0.2167f, { 0.6491f, 0.4669f, 0.4573f }, { 0.313f, 0.032f, -0.949f }, { 0.950f, -0.011f, 0.313f }, -43.1f, 0, 0.627f, 1.0f, 0.000f, -54.0f, 0.000f, -8, 0.0f, 0.0271f, -197.5f, 0.0692f, 15 },
  { 0.2208f, { 0.6445f, 0.4620f, 0.4583f }, { 0.312f, -0.229f, -0.922f }, { 0.946f, -0.016f, 0.325f }, -57.7f, 0, 0.620f, 1.0f, 0.000f, -48.0f, 0.000f, -8, 0.0f, 0.0264f, -207.4f, 0.0692f, 16 },
  { 0.2250f, { 0.6402f, 0.4566f, 0.4576f }, { 0.296f, -0.426f, -0.855f }, { 0.941f, -0.021f, 0.337f }, -69.2f, 0, 0.613f, 1.0f, 0.000f, -40.7f, 0.000f, -8, 0.0f, 0.0257f, -214.0f, 0.0692f, 17 },
  { 0.2292f, { 0.6376f, 0.4497f, 0.4555f }, { 0.271f, -0.575f, -0.772f }, { 0.937f, -0.026f, 0.349f }, -78.5f, 0, 0.605f, 1.0f, 0.000f, -32.7f, 0.000f, -8, 0.0f, 0.0249f, -218.2f, 0.0692f, 18 },
  { 0.2333f, { 0.6378f, 0.4400f, 0.4524f }, { 0.241f, -0.690f, -0.683f }, { 0.932f, -0.031f, 0.361f }, -86.5f, 0, 0.598f, 1.0f, 0.000f, -24.3f, 0.000f, -8, 0.0f, 0.0242f, -220.6f, 0.0692f, 19 },
  { 0.2500f, { 0.6663f, 0.3857f, 0.4441f }, { 0.011f, -0.984f, -0.178f }, { 0.943f, -0.049f, 0.330f }, -124.4f, 0, 0.541f, 1.0f, 0.000f, -16.8f, 0.000f, 0, 0.0f, 0.0226f, -212.4f, 0.0656f, 20 },
  { 0.2667f, { 0.6950f, 0.3240f, 0.4414f }, { -0.219f, -0.959f, 0.178f }, { 0.928f, -0.149f, 0.341f }, -148.5f, 0, 0.473f, 1.0f, 0.000f, -25.4f, 0.000f, 11, 0.0f, 0.0227f, -199.3f, 0.0575f, 21 },
  { 0.2833f, { 0.7289f, 0.2981f, 0.4383f }, { -0.441f, -0.818f, 0.369f }, { 0.880f, -0.313f, 0.356f }, -164.3f, 0, 0.487f, 1.0f, 0.000f, -29.2f, 0.000f, 19, 0.0f, 0.0238f, -194.4f, 0.0510f, 22 },
  { 0.3000f, { 0.7653f, 0.2901f, 0.4333f }, { -0.542f, -0.622f, 0.565f }, { 0.840f, -0.402f, 0.364f }, -178.5f, 0, 0.570f, 1.0f, 0.000f, -27.7f, 0.000f, 23, 0.0f, 0.0234f, -196.6f, 0.0478f, 23 },
  { 0.3167f, { 0.8028f, 0.2974f, 0.4259f }, { -0.517f, -0.391f, 0.761f }, { 0.839f, -0.407f, 0.360f }, -192.5f, 0, 0.693f, 1.0f, 0.000f, -22.4f, 0.000f, 24, 0.0f, 0.0239f, -200.0f, 0.0458f, 24 },
  { 0.3333f, { 0.8482f, 0.3054f, 0.4131f }, { -0.337f, -0.026f, 0.941f }, { 0.881f, -0.363f, 0.305f }, -215.2f, 0, 0.739f, 1.0f, 0.000f, -13.5f, 0.000f, 24, 0.0f, 0.0276f, -204.5f, 0.0435f, 25 },
  { 0.3500f, { 0.8723f, 0.3499f, 0.4032f }, { -0.101f, 0.354f, 0.930f }, { 0.889f, -0.387f, 0.245f }, -239.2f, 0, 0.729f, 1.0f, 0.000f, 1.0f, 0.000f, 22, 0.0f, 0.0319f, -196.6f, 0.0392f, 26 },
  { 0.3667f, { 0.8740f, 0.3812f, 0.3946f }, { 0.113f, 0.713f, 0.692f }, { 0.941f, -0.300f, 0.155f }, -266.2f, 0, 0.649f, 1.0f, 0.000f, 6.8f, 0.000f, 20, 0.0f, 0.0309f, -162.7f, 0.0361f, 27 },
  { 0.3833f, { 0.8593f, 0.4165f, 0.3870f }, { 0.129f, 0.890f, 0.437f }, { 0.988f, -0.152f, 0.019f }, -283.4f, 0, 0.585f, 1.0f, 0.000f, 1.5f, 0.000f, 17, 0.0f, 0.0299f, -126.6f, 0.0346f, 28 },
  { 0.4000f, { 0.8413f, 0.4709f, 0.3796f }, { 0.055f, 0.914f, 0.401f }, { 0.979f, 0.031f, -0.203f }, -284.0f, 0, 0.598f, 1.0f, 0.000f, 4.6f, 0.000f, 13, 0.0f, 0.0306f, -97.8f, 0.0328f, 29 },
  { 0.4167f, { 0.8202f, 0.5256f, 0.3770f }, { -0.076f, 0.872f, 0.483f }, { 0.858f, 0.304f, -0.413f }, -278.1f, 0, 0.615f, 1.0f, 0.000f, 6.4f, 0.000f, 8, 0.0f, 0.0329f, -76.5f, 0.0311f, 30 },
  { 0.4333f, { 0.8049f, 0.5801f, 0.3778f }, { -0.243f, 0.814f, 0.528f }, { 0.629f, 0.547f, -0.553f }, -277.0f, 0, 0.646f, 1.0f, 0.000f, 9.7f, 0.000f, 2, 0.0f, 0.0344f, -54.0f, 0.0291f, 31 },
  { 0.4500f, { 0.8060f, 0.5895f, 0.3799f }, { -0.344f, 0.799f, 0.494f }, { 0.390f, 0.600f, -0.698f }, -280.0f, 0, 0.669f, 1.0f, 0.000f, 9.7f, 0.000f, -3, 0.0f, 0.0341f, -32.9f, 0.0239f, 32 },
  { 0.4667f, { 0.8145f, 0.5713f, 0.3829f }, { -0.375f, 0.799f, 0.469f }, { 0.213f, 0.567f, -0.796f }, -281.4f, 0, 0.689f, 1.0f, 0.000f, 10.3f, 0.000f, -8, 0.0f, 0.0325f, -19.7f, 0.0198f, 33 },
  { 0.4833f, { 0.8288f, 0.5323f, 0.3834f }, { -0.373f, 0.821f, 0.433f }, { 0.061f, 0.488f, -0.871f }, -281.1f, 0, 0.704f, 1.0f, 0.000f, 11.6f, 0.000f, -13, 0.0f, 0.0299f, -14.6f, 0.0190f, 34 },
  { 0.5000f, { 0.8405f, 0.4897f, 0.3830f }, { -0.355f, 0.853f, 0.381f }, { -0.093f, 0.373f, -0.923f }, -279.5f, 0, 0.712f, 1.0f, 0.000f, 12.9f, 0.000f, -18, 0.0f, 0.0271f, -13.9f, 0.0201f, 35 },
  { 0.5167f, { 0.8411f, 0.4698f, 0.3843f }, { -0.401f, 0.851f, 0.341f }, { -0.177f, 0.293f, -0.940f }, -278.3f, 0, 0.717f, 1.0f, 0.000f, 13.8f, 0.000f, -21, 0.0f, 0.0251f, -14.3f, 0.0213f, 36 },
  { 0.5333f, { 0.8361f, 0.4538f, 0.3863f }, { -0.440f, 0.848f, 0.297f }, { -0.206f, 0.227f, -0.952f }, -277.8f, 0, 0.718f, 1.0f, 0.000f, 14.2f, 0.000f, -22, 0.0f, 0.0243f, -14.7f, 0.0219f, 37 },
  { 0.5500f, { 0.8309f, 0.4512f, 0.3882f }, { -0.472f, 0.833f, 0.287f }, { -0.219f, 0.205f, -0.954f }, -277.8f, 0, 0.718f, 1.0f, 0.000f, 14.2f, 0.000f, -22, 0.0f, 0.0243f, -14.7f, 0.0219f, 38 },
  { 0.5667f, { 0.8245f, 0.4548f, 0.3899f }, { -0.495f, 0.822f, 0.280f }, { -0.201f, 0.205f, -0.958f }, -277.8f, 0, 0.718f, 1.0f, 0.000f, 14.2f, 0.000f, -22, 0.0f, 0.0243f, -14.7f, 0.0219f, 39 },
  { 0.5833f, { 0.8182f, 0.4603f, 0.3912f }, { -0.492f, 0.826f, 0.276f }, { -0.140f, 0.238f, -0.961f }, -277.8f, 0, 0.718f, 1.0f, 0.000f, 14.2f, 0.000f, -22, 0.0f, 0.0243f, -14.7f, 0.0219f, 40 },
  { 0.6000f, VK_AIM_R, VK_AIM_GRIP },
};
static const VKey vk_aim_l[] = {
  { 0.000f, VK_IDLE_L },
  { 0.017f, { 0.6273f, 1.0311f, 0.258f }, { 0.171f, 0.982f, -0.074f }, { -0.663f, 0.171f, 0.729f }, 90.0f, 0, 0.00f, 0.00f, 0.000f, 0, 0.000f, 0, 15.0f, 0.000f, 0 },
  { 0.033f, { 0.4957f, 0.7529f, 0.330f }, { 0.827f, 0.543f, -0.146f }, { -0.563f, 0.802f, -0.199f }, 90.0f, 0, 0.00f, 0.00f, 0.000f, 0, 0.000f, 0, 15.6f, 0.000f, 0 },
  { 0.050f, { 0.5149f, 0.7911f, 0.345f }, { 0.669f, 0.737f, 0.091f }, { -0.041f, 0.159f, -0.986f }, 90.0f, 0, 0.00f, 0.00f, 0.000f, 0, 0.000f, 0, 0.0f, 0.000f, 0 },
  { 0.067f, { 0.4402f, 0.7785f, 0.322f }, { 0.452f, 0.889f, 0.080f }, { -0.314f, 0.242f, -0.918f }, 90.0f, 0, 0.00f, 0.00f, 0.000f, 0, 0.000f, 0, 0.0f, 0.000f, 0 },
  { 0.083f, { 0.3988f, 0.7390f, 0.314f }, { 0.559f, 0.825f, 0.084f }, { 0.041f, 0.074f, -0.996f }, 90.0f, 0, 0.00f, 0.00f, 0.000f, 0, 0.000f, 0, 0.1f, 0.000f, 0 },
  { 0.100f, { 0.3519f, 0.7693f, 0.353f }, { 0.383f, 0.921f, 0.074f }, { 0.089f, 0.043f, -0.995f }, 90.0f, 0, 0.00f, 0.00f, 0.000f, 0, 0.000f, 0, 0.1f, 0.000f, 0 },
  { 0.117f, { 0.3093f, 0.7683f, 0.358f }, { 0.481f, 0.873f, 0.075f }, { 0.121f, 0.018f, -0.992f }, 90.0f, 0, 0.00f, 0.00f, 0.000f, 0, 0.000f, 0, 0.1f, 0.000f, 0 },
  { 0.133f, { 0.2529f, 0.8320f, 0.446f }, { 0.533f, 0.843f, 0.074f }, { 0.055f, 0.053f, -0.997f }, 90.0f, 0, 0.00f, 0.00f, 0.000f, 0, 0.000f, 0, 0.1f, 0.000f, 0 },
  { 0.150f, { 0.2679f, 0.8257f, 0.453f }, { 0.547f, 0.834f, 0.069f }, { -0.208f, 0.215f, -0.954f }, 90.0f, 0, 0.00f, 0.00f, 0.000f, 0, 0.000f, 0, 0.1f, 0.000f, 0 },
  { 0.167f, { 0.2381f, 0.8789f, 0.514f }, { 0.598f, 0.798f, 0.078f }, { -0.040f, 0.127f, -0.991f }, 90.0f, 0, 0.00f, 0.00f, 0.000f, 0, 0.000f, 0, 0.1f, 0.000f, 0 },
  { 0.183f, { 0.2404f, 0.8743f, 0.490f }, { 0.607f, 0.790f, 0.082f }, { -0.082f, 0.165f, -0.983f }, 90.0f, 0, 0.00f, 0.00f, 0.000f, 0, 0.000f, 0, 0.1f, 0.000f, 0 },
  { 0.200f, { 0.2351f, 0.8829f, 0.475f }, { 0.597f, 0.798f, 0.087f }, { -0.072f, 0.161f, -0.984f }, 90.0f, 0, 0.00f, 0.00f, 0.000f, 0, 0.000f, 0, 0.1f, 0.000f, 0 },
  { 0.217f, { 0.1592f, 0.9308f, 0.524f }, { 0.126f, 0.404f, 0.906f }, { 0.774f, 0.532f, -0.344f }, 90.0f, 0, 0.00f, 0.00f, 0.000f, 0, 0.000f, 0, 0.1f, 0.000f, 0 },
  { 0.233f, { 0.1708f, 0.9252f, 0.487f }, { 0.133f, 0.474f, 0.871f }, { 0.727f, 0.551f, -0.411f }, 90.0f, 0, 0.00f, 0.00f, 0.000f, 0, 0.000f, 0, 0.1f, 0.000f, 0 },
  { 0.250f, { 0.1774f, 0.9125f, 0.486f }, { 0.191f, 0.514f, 0.836f }, { 0.720f, 0.506f, -0.476f }, 90.0f, 0, 0.00f, 0.00f, 0.000f, 0, 0.000f, 0, 0.1f, 0.000f, 0 },
  { 0.267f, { 0.2044f, 0.9191f, 0.479f }, { 0.279f, 0.492f, 0.825f }, { 0.513f, 0.649f, -0.561f }, 90.0f, 0, 0.00f, 0.00f, 0.000f, 0, 0.000f, 0, 0.1f, 0.000f, 0 },
  { 0.283f, { 0.2166f, 0.9204f, 0.491f }, { 0.354f, 0.537f, 0.766f }, { 0.335f, 0.692f, -0.640f }, 90.0f, 0, 0.00f, 0.00f, 0.000f, 0, 0.000f, 0, 0.1f, 0.000f, 0 },
  { 0.300f, { 0.2272f, 0.9269f, 0.500f }, { 0.374f, 0.499f, 0.782f }, { 0.305f, 0.730f, -0.612f }, 90.0f, 0, 0.00f, 0.00f, 0.000f, 0, 0.000f, 0, 0.1f, 0.000f, 0 },
  { 0.317f, { 0.2378f, 0.9088f, 0.500f }, { 0.565f, 0.627f, 0.536f }, { 0.020f, 0.639f, -0.769f }, 90.0f, 0, 0.00f, 0.00f, 0.000f, 0, 0.000f, 0, 0.1f, 0.000f, 0 },
  { 0.333f, { 0.2262f, 0.9003f, 0.497f }, { 0.524f, 0.614f, 0.590f }, { 0.265f, 0.541f, -0.799f }, 90.0f, 0, 0.00f, 0.00f, 0.000f, 0, 0.000f, 0, 0.1f, 0.000f, 0 },
  { 0.350f, { 0.2212f, 0.9054f, 0.483f }, { 0.441f, 0.542f, 0.715f }, { 0.399f, 0.595f, -0.697f }, 90.0f, 0, 0.00f, 0.00f, 0.000f, 0, 0.000f, 0, 0.1f, 0.000f, 0 },
  { 0.367f, { 0.2127f, 0.9151f, 0.465f }, { 0.335f, 0.477f, 0.812f }, { 0.448f, 0.678f, -0.583f }, 90.0f, 0, 0.00f, 0.00f, 0.000f, 0, 0.000f, 0, 0.1f, 0.000f, 0 },
  { 0.383f, { 0.2112f, 0.9210f, 0.458f }, { 0.314f, 0.460f, 0.830f }, { 0.412f, 0.722f, -0.556f }, 90.0f, 0, 0.00f, 0.00f, 0.000f, 0, 0.000f, 0, 0.1f, 0.000f, 0 },
  { 0.400f, { 0.2110f, 0.9140f, 0.470f }, { 0.357f, 0.505f, 0.786f }, { 0.411f, 0.671f, -0.617f }, 90.0f, 0, 0.00f, 0.00f, 0.000f, 0, 0.000f, 0, 0.1f, 0.000f, 0 },
  { 0.417f, { 0.2140f, 0.9180f, 0.473f }, { 0.389f, 0.520f, 0.760f }, { 0.360f, 0.674f, -0.645f }, 90.0f, 0, 0.00f, 0.00f, 0.000f, 0, 0.000f, 0, 0.1f, 0.000f, 0 },
  { 0.433f, { 0.2196f, 0.9154f, 0.495f }, { 0.437f, 0.528f, 0.728f }, { 0.308f, 0.673f, -0.672f }, 90.0f, 0, 0.00f, 0.00f, 0.000f, 0, 0.000f, 0, 0.1f, 0.000f, 0 },
  { 0.450f, { 0.2300f, 0.8975f, 0.536f }, { 0.598f, 0.749f, 0.285f }, { 0.178f, 0.224f, -0.958f }, 90.0f, 0, 0.00f, 0.00f, 0.000f, 0, 0.000f, 0, 0.3f, 0.000f, 0 },
  { 0.467f, { 0.2292f, 0.8932f, 0.534f }, { 0.609f, 0.759f, 0.233f }, { 0.169f, 0.163f, -0.972f }, 90.0f, 0, 0.00f, 0.00f, 0.000f, 0, 0.000f, 0, 0.3f, 0.000f, 0 },
  { 0.483f, { 0.2274f, 0.8902f, 0.530f }, { 0.603f, 0.765f, 0.226f }, { 0.211f, 0.120f, -0.970f }, 90.0f, 0, 0.00f, 0.00f, 0.000f, 0, 0.000f, 0, 0.3f, 0.000f, 0 },
  { 0.500f, { 0.2233f, 0.8890f, 0.521f }, { 0.588f, 0.778f, 0.221f }, { 0.233f, 0.099f, -0.968f }, 90.0f, 0, 0.00f, 0.00f, 0.000f, 0, 0.000f, 0, 0.3f, 0.000f, 0 },
  { 0.517f, { 0.2223f, 0.8870f, 0.517f }, { 0.584f, 0.783f, 0.216f }, { 0.227f, 0.098f, -0.969f }, 90.0f, 0, 0.00f, 0.00f, 0.000f, 0, 0.000f, 0, 0.3f, 0.000f, 0 },
  { 0.533f, { 0.2289f, 0.8854f, 0.498f }, { 0.550f, 0.809f, 0.207f }, { 0.014f, 0.238f, -0.971f }, 90.0f, 0, 0.00f, 0.00f, 0.000f, 0, 0.000f, 0, 0.3f, 0.000f, 0 },
  { 0.550f, { 0.2253f, 0.8785f, 0.497f }, { 0.561f, 0.808f, 0.181f }, { 0.057f, 0.180f, -0.982f }, 90.0f, 0, 0.00f, 0.00f, 0.000f, 0, 0.000f, 0, 0.4f, 0.000f, 0 },
  { 0.567f, { 0.2239f, 0.8859f, 0.504f }, { 0.576f, 0.798f, 0.177f }, { 0.090f, 0.154f, -0.984f }, 90.0f, 0, 0.00f, 0.00f, 0.000f, 0, 0.000f, 0, 0.4f, 0.000f, 0 },
  { 0.583f, { 0.2198f, 0.8836f, 0.497f }, { 0.581f, 0.795f, 0.177f }, { 0.137f, 0.120f, -0.983f }, 90.0f, 0, 0.00f, 0.00f, 0.000f, 0, 0.000f, 0, 0.4f, 0.000f, 0 },
  { 0.600f, { 0.2193f, 0.8765f, 0.484f }, { 0.584f, 0.791f, 0.182f }, { 0.180f, 0.092f, -0.979f }, 90.0f, 0, 0.00f, 0.00f, 0.000f, 0, 0.000f, 0, 0.4f, 0.000f, 0 },
  { 0.617f, { 0.2231f, 0.8504f, 0.460f }, { 0.615f, 0.767f, 0.185f }, { 0.184f, 0.089f, -0.979f }, 90.0f, 0, 0.00f, 0.00f, 0.000f, 0, 0.000f, 0, 0.4f, 0.000f, 0 },
  { 0.633f, VK_AIM_L },
};
// Throw (rec 22.10 s): the right hand whips forward and out at the top right in 5 frames, the knife in its grip
// until KNIFE_RELEASE (the key at 0.067 s), the fingers open after it; the left arm reaches
// forward across the bottom until 0.30 s, the empty right hand sweeps from the top right to the lower left
// (0.35 to 0.43 s). Both stay out of the frame while the knife is away. The wind-up keeps the hold's grip, so nothing moves in the hand before the release;
// the hand's turn about the blade is the least the wrist allows (own/aim_soma/throwcancel.py).
static const VKey vk_throw_r[] = {
  { 0.000f, VK_AIM_R, VK_AIM_GRIP },
  { 0.0170f, { 0.8400f, 0.4600f, 0.4022f }, { -0.542f, 0.782f, 0.309f }, { -0.309f, 0.157f, -0.938f }, -277.8f, 0, 0.718f, 1.0f, 0.000f, 14.2f, 0.000f, 10, 0.0f, 0.0243f, -14.7f, 0.0219f, 1 },
  { 0.0330f, { 0.8000f, 0.3600f, 0.4172f }, { -0.752f, 0.252f, 0.609f }, { -0.576f, 0.197f, -0.793f }, -277.8f, 0, 0.718f, 1.0f, 0.030f, 14.2f, 0.000f, -10, 0.0f, 0.0243f, -14.7f, 0.0219f, 1 },
  { 0.0500f, { 0.8600f, 0.2600f, 0.4322f }, { -0.685f, 0.008f, 0.729f }, { -0.728f, 0.033f, -0.685f }, -277.8f, 0, 0.718f, 1.0f, 0.060f, 14.2f, 0.000f, -30, 0.0f, 0.0243f, -14.7f, 0.0219f, 1 },
  { 0.0670f, { 1.0000f, 0.1400f, 0.4422f }, { -0.682f, -0.043f, 0.730f }, { -0.716f, -0.169f, -0.678f }, -277.8f, 0, 0.718f, 1.0f, 0.080f, 14.2f, 0.000f, -40, 0.0f, 0.0243f, -14.7f, 0.0219f, 1 },
  { 0.083f, { 1.2f, 0.02f, 0.42f }, { -0.5f, 0.0f, 0.9f }, { 0.00f, 0.75f, -0.65f }, HAND_GRIP_FWD, 0, 0.0f, 0.0f, 0.1f, 0, 0.1f, 0 },
  { 0.150f, { 1.5f, 0.0f, -0.42f }, { -0.5f, 0.0f, 0.9f }, { -0.34f, 0.92f, -0.19f }, HAND_GRIP_FWD, 0, 0.0f, 0.0f, 0.1f, 0, 0.3f, 0 },
  { 0.330f, { 1.25f, 0.12f, -0.46f }, { -0.5f, 0.6f, 0.6f }, { -0.64f, 0.20f, -0.74f }, HAND_GRIP_FWD, 0, 0.0f, 0.0f, 0.0f, 0, 0.3f, 30 },
  { 0.367f, { 0.8f, 0.3f, 0.5f }, { -0.6f, 0.6f, 0.5f }, { -0.44f, 0.27f, -0.85f }, HAND_GRIP_FWD, 0, 0.0f, 0.0f, 0.0f, 0, 0.0f, 40 },
  { 0.383f, { 0.6f, 0.38f, 0.5f }, { -0.8f, 0.2f, 0.5f }, { -0.29f, 0.64f, -0.71f }, HAND_GRIP_FWD, 0, 0.0f, 0.0f, 0.0f, 0, 0.0f, 40 },
  { 0.400f, { 0.45f, 0.5f, 0.48f }, { -0.8f, -0.2f, 0.5f }, { -0.50f, 0.69f, -0.52f }, HAND_GRIP_FWD, 0, 0.0f, 0.0f, 0.0f, 0, 0.0f, 0 },
  { 0.417f, { 0.4f, 0.75f, 0.46f }, { -0.7f, -0.6f, 0.4f }, { -0.71f, 0.47f, -0.53f }, HAND_GRIP_FWD, 0, 0.0f, 0.0f, 0.0f, 0, 0.0f, -20 },
  { 0.450f, { 0.35f, 1.5f, -0.45f }, { -0.7f, -0.6f, 0.4f }, { -0.71f, 0.63f, -0.31f }, HAND_GRIP_FWD, 0, 0.0f, 0.0f, 0.0f, 0, 0.0f, -40 },
  { 0.550f, { 0.8f, 1.5f, -0.45f }, { -1.0f, -0.05f, 0.05f }, { 0.00f, 0.75f, -0.65f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
};
static const VKey vk_throw_l[] = {
  { 0.000f, VK_AIM_L },
  { 0.100f, { 0.42f, 0.9f, 0.42f }, { 0.9f, 0.25f, 0.35f }, { -0.20f, 0.96f, -0.17f }, 90, 0, 0.0f, 0.0f, 0.0f, 0, 0.0f, 0 },
  { 0.300f, { 0.43f, 0.9f, 0.42f }, { 0.9f, 0.25f, 0.35f }, { 0.40f, -0.16f, -0.90f }, 90, 0, 0.0f, 0.0f, 0.0f, 0, 0.0f, -20 },
  { 0.350f, { 0.2f, 1.6f, -0.4f }, { 0.8f, 0.45f, 0.4f }, { 0.22f, 0.39f, -0.89f }, 90, 0, 0.0f, 0.0f, 0.0f, 0, 0.0f, -20 },
  { 0.450f, { 0.45f, 1.75f, -0.34f }, { 0.82f, 0.57f, -0.05f }, { -0.41f, 0.53f, -0.74f }, 90, 0, 0.0f, 0.0f, 0.0f, 0, 0.0f, -20 },
};
// Aim cancel (rec 25.85 s): the right hand and the knife leave at the top right in 3 frames, the left drops; from
// 0.42 s the blade comes in at the bottom tip up and tilts over into the idle. The first keys keep the hold's grip; the fist's returns out of the frame.
static const VKey vk_cancel_r[] = {
  { 0.000f, VK_AIM_R, VK_AIM_GRIP },
  { 0.0170f, { 0.9300f, 0.3800f, 0.4022f }, { -0.494f, 0.818f, 0.296f }, { -0.077f, 0.298f, -0.952f }, -277.8f, 0, 0.718f, 1.0f, 0.000f, 14.2f, 0.000f, 10, 0.0f, 0.0243f, -14.7f, 0.0219f, 1 },
  { 0.0330f, { 1.0500f, 0.2500f, 0.4122f }, { -0.428f, 0.780f, 0.456f }, { -0.227f, 0.395f, -0.890f }, -277.8f, 0, 0.718f, 1.0f, 0.000f, 14.2f, 0.000f, 0, 0.0f, 0.0243f, -14.7f, 0.0219f, 1 },
  { 0.0500f, { 1.3000f, 0.0000f, 0.4122f }, { -0.443f, 0.772f, 0.456f }, { -0.285f, 0.361f, -0.888f }, -277.8f, 0, 0.718f, 1.0f, 0.000f, 14.2f, 0.100f, 0, 0.0f, 0.0243f, -14.7f, 0.0219f, 1 },
  { 0.1500f, { 1.7000f, 0.8000f, -0.4000f }, { -0.443f, 0.772f, 0.456f }, { -0.285f, 0.361f, -0.888f }, -277.8f, 0, 0.718f, 1.0f, 0.000f, 14.2f, 0.300f, 0, 0.0f, 0.0243f, -14.7f, 0.0219f, 1 },
  { 0.300f, { 0.8f, 1.5f, -0.45f }, { -1.0f, -0.05f, 0.05f }, { 0.00f, 0.75f, -0.65f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.383f, { 0.8f, 1.75f, -0.5f }, { -0.15f, 1.0f, 0.1f }, { 0.99f, 0.15f, -0.02f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 30 },
  { 0.417f, { 0.74f, 1.6f, 0.5f }, { -0.15f, 1.0f, 0.1f }, { 0.98f, 0.16f, -0.11f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 30 },
  { 0.433f, { 0.72f, 1.5f, 0.5f }, { -0.15f, 1.0f, 0.1f }, { 0.46f, 0.16f, -0.88f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 30 },
  { 0.450f, { 0.69f, 1.3f, 0.5f }, { -0.25f, 1.0f, 0.1f }, { 0.82f, 0.26f, -0.51f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.483f, { 0.63f, 1.02f, 0.5f }, { -0.6f, 0.8f, 0.08f }, { 0.80f, 0.60f, -0.04f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.517f, { 0.565f, 0.85f, 0.5f }, { -0.9f, 0.4f, 0.05f }, { 0.26f, 0.67f, -0.70f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.550f, { 0.55f, 0.79f, 0.5f }, { -1.0f, 0.1f, 0.05f }, { 0.04f, 0.75f, -0.66f }, HAND_GRIP_FWD, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
  { 0.583f, VK_IDLE_R, 0, 0.0f, 1.0f, 0.0f, 0, 0.0f, 0 },
};
static const VKey vk_cancel_l[] = {
  { 0.000f, VK_AIM_L },
  { 0.050f, { 0.15f, 1.6f, -0.36f }, { 0.6f, 0.75f, 0.25f }, { 0.13f, 0.22f, -0.97f }, 90, 0, 0.0f, 0.0f, 0.0f, 0, 0.0f, 0 },
  { 0.450f, { 0.45f, 1.75f, -0.34f }, { 0.82f, 0.57f, -0.05f }, { -0.41f, 0.53f, -0.74f }, 90, 0, 0.0f, 0.0f, 0.0f, 0, 0.0f, -10 },
  { 0.583f, VK_IDLE_L },
};
enum { VC_IDLE, VC_DRAW, VC_HOLSTER, VC_SWIPE_LR, VC_SWIPE_RL, VC_SWIPE_UP, VC_CHARGE, VC_STAB, VC_AIM, VC_THROW, VC_CANCEL, VC_N };
// A clip: its two tracks, the s a start cross-fades from the pose shown at that moment, and whether its end goes to the idle or holds.
static VIEW_CLIP_QUAL struct { const VKey *k[2]; unsigned char n[2]; float fade; int to_idle; } view_clip[VC_N] = {
  [VC_IDLE] = { { vk_idle_r, vk_idle_l }, { 1, 1 }, 0.12f, 0 },
#define VCLIP(c, n, fade, idle) [c] = { { vk_##n##_r, vk_##n##_l }, { sizeof vk_##n##_r / sizeof(VKey), sizeof vk_##n##_l / sizeof(VKey) }, fade, idle }
  VCLIP(VC_DRAW, draw, 0.08f, 1), VCLIP(VC_HOLSTER, holster, 0.05f, 0),
  VCLIP(VC_SWIPE_LR, swipe_lr, 0.04f, 1), VCLIP(VC_SWIPE_RL, swipe_rl, 0.03f, 1), VCLIP(VC_SWIPE_UP, swipe_up, 0.03f, 1),
  VCLIP(VC_CHARGE, charge, 0.05f, 0), VCLIP(VC_STAB, stab, 0.03f, 1), VCLIP(VC_AIM, aim, 0.05f, 0),
  VCLIP(VC_THROW, throw, 0.02f, 0), VCLIP(VC_CANCEL, cancel, 0.03f, 1),
};
#undef VCLIP
#define VIEW_CHAIN 1.5f   // [chosen] s after a swipe starts in which the next one continues the chain: left to right, then right to left and up in turn


static void view_key(const VKey *k, int left, VArm *o) {
  float sx = left ? 1.0f : -1.0f;
  float z = fabsf(k->p[2]);
  o->a[0] = sx * (k->p[0] - 0.5f) * 2.0f * z * VIEW_TANV * VIEW_ASPECT;
  o->a[1] = (0.5f - k->p[1]) * 2.0f * z * VIEW_TANV;
  o->a[2] = z;
  float d[3] = { sx * k->d[0], k->d[1], k->d[2] }, n[3] = { sx * k->n[0], k->n[1], k->n[2] };
  norm3(d);
  // The blade at g in the palm onto d, then turned about d until the back of the hand faces n.
  float g = k->g * (PI / 180.0f);
  const float bl[3] = { -sinf(g), 0.0f, cosf(g) }, yl[3] = { 0.0f, 1.0f, 0.0f };
  float y1[3];
  qarc(bl, d, o->hq);
  qrot(o->hq, yl, y1);
  float nd = n[0] * d[0] + n[1] * d[1] + n[2] * d[2];
  for (int r = 0; r < 3; r++) n[r] -= nd * d[r];
  float ang = atan2f((y1[1] * n[2] - y1[2] * n[1]) * d[0] + (y1[2] * n[0] - y1[0] * n[2]) * d[1] + (y1[0] * n[1] - y1[1] * n[0]) * d[2],
                     y1[0] * n[0] + y1[1] * n[1] + y1[2] * n[2]);
  float sn = sinf(0.5f * ang), tw[4] = { d[0] * sn, d[1] * sn, d[2] * sn, cosf(0.5f * ang) };
  qmul(tw, o->hq, o->hq);
  o->ang = k->g + k->spin; o->ax = k->ax; o->curl = k->curl; o->lunge = k->lunge; o->flip = k->flip; o->shift = k->shift; o->swv = k->swv; o->spread = k->spread; o->side = k->side; o->roll = k->roll;
  o->drop = k->drop; o->pose = k->pose > 0.0f;
  memcpy(o->digit, hand_pose[(int)k->pose], sizeof o->digit);
}

// a toward b by k; the knife's angle goes the way the numbers say (a twirl is more than half a turn).
static void view_mix(const VArm *a, const VArm *b, float k, VArm *o) {
  for (int r = 0; r < 3; r++) o->a[r] = a->a[r] + (b->a[r] - a->a[r]) * k;
  mix_q(a->hq, b->hq, k, o->hq);
  o->ang = a->ang + (b->ang - a->ang) * k; o->ax = a->ax + (b->ax - a->ax) * k;
  o->curl = a->curl + (b->curl - a->curl) * k; o->lunge = a->lunge + (b->lunge - a->lunge) * k;
  o->flip = a->flip + (b->flip - a->flip) * k; o->shift = a->shift + (b->shift - a->shift) * k; o->swv = a->swv + (b->swv - a->swv) * k;
  o->spread = a->spread + (b->spread - a->spread) * k; o->side = a->side + (b->side - a->side) * k; o->roll = a->roll + (b->roll - a->roll) * k;
  o->drop = a->drop + (b->drop - a->drop) * k; o->pose = a->pose + (b->pose - a->pose) * k;
  float kd = a->pose <= 0.0f ? 1.0f : b->pose <= 0.0f ? 0.0f : k;   // a side without a pose has no angles to mix
  for (int f = 0; f < 5; f++) for (int i = 0; i < 4; i++) o->digit[f][i] = a->digit[f][i] + (b->digit[f][i] - a->digit[f][i]) * kd;
}

// A track at t: the place on a Hermite curve through the keys (it stops at the ends and where a key repeats
// its neighbour's place), the rest mixed between the two keys around t. 1 when both of them are out of the frame.
static int view_track(const VKey *k, int n, int left, float t, VArm *o) {
  int i = 0;
  while (i < n - 2 && t >= k[i + 1].t) i++;
  if (n == 1 || t <= k[0].t) { view_key(k, left, o); return k[0].p[2] < 0.0f; }
  if (t >= k[n - 1].t) { view_key(k + n - 1, left, o); return k[n - 1].p[2] < 0.0f; }
  VArm a, b, c;
  view_key(k + i, left, &a);
  view_key(k + i + 1, left, &b);
  float dt = k[i + 1].t - k[i].t, u = (t - k[i].t) / dt, u2 = u * u, u3 = u2 * u;
  view_mix(&a, &b, u, o);
  float m0[3] = { 0, 0, 0 }, m1[3] = { 0, 0, 0 };
  if (i > 0) {
    view_key(k + i - 1, left, &c);
    float w = dt / (k[i + 1].t - k[i - 1].t);
    if (fabsf(c.a[0] - a.a[0]) + fabsf(c.a[1] - a.a[1]) + fabsf(c.a[2] - a.a[2]) > 1e-5f)
      for (int r = 0; r < 3; r++) m0[r] = (b.a[r] - c.a[r]) * w;
  }
  if (i + 2 < n) {
    view_key(k + i + 2, left, &c);
    float w = dt / (k[i + 2].t - k[i].t);
    if (fabsf(c.a[0] - b.a[0]) + fabsf(c.a[1] - b.a[1]) + fabsf(c.a[2] - b.a[2]) > 1e-5f)
      for (int r = 0; r < 3; r++) m1[r] = (c.a[r] - a.a[r]) * w;
  }
  if (fabsf(b.a[0] - a.a[0]) + fabsf(b.a[1] - a.a[1]) + fabsf(b.a[2] - a.a[2]) > 1e-5f)
    for (int r = 0; r < 3; r++)
      o->a[r] = (2.0f * u3 - 3.0f * u2 + 1.0f) * a.a[r] + (u3 - 2.0f * u2 + u) * m0[r] + (3.0f * u2 - 2.0f * u3) * b.a[r] + (u3 - u2) * m1[r];
  return k[i].p[2] < 0.0f && k[i + 1].p[2] < 0.0f;
}

#define VK_L (KUNAI_L * VIEW_KNIFE_SCALE)
#define VK_REF (0.5f * (KUNAI_GRIP_0 + KUNAI_GRIP_1))   // the grip's middle, as a share of the length from the pommel's back

static float box2(float a, float b) { return hypotf(fmaxf(a, 0.0f), fmaxf(b, 0.0f)) + fminf(fmaxf(a, b), 0.0f); }
static float box3(float a, float b, float c) {
  float x = fmaxf(a, 0.0f), y = fmaxf(b, 0.0f), z = fmaxf(c, 0.0f);
  return sqrtf(x * x + y * y + z * z) + fminf(fmaxf(a, fmaxf(b, c)), 0.0f);
}
// m from a point (the knife's axes: width, thickness, along from the grip's middle) to the knife's surface,
// negative inside: pommel, grip and guard as boxes, the blade as a slab under its outline's hull (kunai.h).
static float knife_sdf(const float q[3]) {
  static const float edge[][2] = KUNAI_EDGE_HULL;
  float x = fabsf(q[0]), y = fabsf(q[1]), z = q[2] + VK_REF * VK_L;
  float dp = box3(x - KUNAI_POMMEL_W * VK_L, y - KUNAI_POMMEL_T * VK_L, fabsf(z - 0.5f * KUNAI_GRIP_0 * VK_L) - 0.5f * KUNAI_GRIP_0 * VK_L);
  float dh = box3(x - KUNAI_GRIP_W * VK_L, y - KUNAI_GRIP_T * VK_L, fabsf(z - 0.5f * (KUNAI_GRIP_0 + KUNAI_GRIP_1) * VK_L) - 0.5f * (KUNAI_GRIP_1 - KUNAI_GRIP_0) * VK_L);
  float dg = box3(x - KUNAI_GUARD_W * VK_L, y - KUNAI_GUARD_T * VK_L, fabsf(z - 0.5f * (KUNAI_GRIP_1 + KUNAI_GUARD_1) * VK_L) - 0.5f * (KUNAI_GUARD_1 - KUNAI_GRIP_1) * VK_L);
  float in = KUNAI_GUARD_1 * VK_L - z;
  for (int i = 0; i + 1 < (int)(sizeof edge / sizeof edge[0]); i++) {
    float du = edge[i + 1][0] - edge[i][0], dw = edge[i + 1][1] - edge[i][1], l = sqrtf(du * du + dw * dw);
    in = fmaxf(in, ((z - edge[i][0] * VK_L) * -dw + (x - edge[i][1] * VK_L) * du) / l);
  }
  return fminf(fminf(dp, dh), fminf(dg, box2(in, y - KUNAI_HALF_T * VK_L)));
}
static float knife_dist(const VKnife *k, const float p[3]) {
  float v[3] = { p[0] - k->o[0], p[1] - k->o[1], p[2] - k->o[2] };
  float q[3] = { v[0] * k->r[0] + v[1] * k->r[1] + v[2] * k->r[2], v[0] * k->u[0] + v[1] * k->u[1] + v[2] * k->u[2], v[0] * k->d[0] + v[1] * k->d[1] + v[2] * k->d[2] };
  return knife_sdf(q);
}
// m from a point to the palm's box, negative inside. hollow: the box as the finger tips of a fist meet it, the
// palm's surface under the knuckles (PALM_HOLLOW_Y) instead of the heel's.
static float palm_dist_to(const float p[3], float low) {
  return box3(fabsf(p[0] - 0.5f * (palm_lo[0] + palm_hi[0])) - 0.5f * (palm_hi[0] - palm_lo[0]),
              fabsf(p[1] - 0.5f * (low + palm_hi[1])) - 0.5f * (palm_hi[1] - low),
              fabsf(p[2] - 0.5f * (palm_lo[2] + palm_hi[2])) - 0.5f * (palm_hi[2] - palm_lo[2]));
}
static float palm_dist(const float p[3]) { return palm_dist_to(p, palm_lo[1]); }
static float seg_dist(const float p[3], const float a[3], const float b[3]) {
  float d[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] }, v[3] = { p[0] - a[0], p[1] - a[1], p[2] - a[2] };
  float t = fminf(fmaxf((v[0] * d[0] + v[1] * d[1] + v[2] * d[2]) / fmaxf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2], 1e-12f), 0.0f), 1.0f);
  for (int r = 0; r < 3; r++) v[r] -= d[r] * t;
  return sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
}

// The thumb's first joint for its metacarpal `palmar` rad below the palm's plane and `radial` rad from the
// fingers' direction toward the thumb's side, turned about the metacarpal until the side the thumb bends to
// (-y at rest) faces the point under the grip: the thumb opposes the fingers in every pose.
static void thumb_cmc(float palmar, float radial, float q[4]) {
  const float *o1 = soma77_offset + (SOMA77_RIGHT_SHOULDER + 4) * 3, *o2 = o1 + 3;
  float v0[3] = { o2[0], o2[1], o2[2] }, l = norm3(v0), m[3] = { -cosf(palmar) * cosf(radial), -sinf(palmar), cosf(palmar) * sinf(radial) };
  float p0[3] = { v0[1] * v0[0], v0[1] * v0[1] - 1.0f, v0[1] * v0[2] }, p1[3];   // -y less its part along the metacarpal
  norm3(p0);
  qarc(v0, m, q);
  qrot(q, p0, p1);
  float c[3] = { HAND_GRIP_X - o1[0] - l * m[0], HAND_FACE_Y - o1[1] - l * m[1], HAND_GRIP_Z - o1[2] - l * m[2] };
  float cm = c[0] * m[0] + c[1] * m[1] + c[2] * m[2];
  for (int r = 0; r < 3; r++) c[r] -= cm * m[r];
  float ang = atan2f((p1[1] * c[2] - p1[2] * c[1]) * m[0] + (p1[2] * c[0] - p1[0] * c[2]) * m[1] + (p1[0] * c[1] - p1[1] * c[0]) * m[2],
                     p1[0] * c[0] + p1[1] * c[1] + p1[2] * c[2]);
  float sn = sinf(0.5f * ang), tw[4] = { m[0] * sn, m[1] * sn, m[2] * sn, cosf(0.5f * ang) };
  qmul(tw, q, q);
}

// A digit (f: -1 the thumb, 0 to 3 index to pinky) at the closures x (0 its open pose, 1 its goal): the ends
// of its three bones p, and its local rotations q if asked (4 for the thumb, 5 for a finger).
static void digit_pose(int f, const float open[4], const float goal[4], const float x[3], float p[4][3], float (*q)[4]) {
  float a[4], acc[4], v[3];
  for (int i = 0; i < 4; i++) a[i] = (open[i] + (goal[i] - open[i]) * x[i < 3 ? i : 0]) * DEG;
  const float *o = soma77_offset + (SOMA77_RIGHT_SHOULDER + (f < 0 ? 4 : 8 + 5 * f)) * 3;
  float l[3][4] = { { 0, 0, 0, 1 }, { 0.0f, 0.0f, sinf(0.5f * a[1]), cosf(0.5f * a[1]) }, { 0.0f, 0.0f, sinf(0.5f * a[2]), cosf(0.5f * a[2]) } };
  if (f < 0) {
    thumb_cmc(a[0], a[3], l[0]);
    memcpy(p[0], o, sizeof p[0]);
  } else {
    const float sy[4] = { 0.0f, sinf(0.5f * a[3]), 0.0f, cosf(0.5f * a[3]) }, fz[4] = { 0.0f, 0.0f, sinf(0.5f * a[0]), cosf(0.5f * a[0]) };
    qmul(sy, fz, l[0]);
    for (int r = 0; r < 3; r++) p[0][r] = o[r] + o[3 + r];
    o += 3;
  }
  memcpy(acc, l[0], sizeof acc);
  for (int i = 1; i < 4; i++) {
    qrot(acc, o + 3 * i, v);
    for (int r = 0; r < 3; r++) p[i][r] = p[i - 1][r] + v[r];
    if (i < 3) qmul(acc, l[i], acc);
  }
  if (!q) return;
  static const float still[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
  if (f >= 0) memcpy(*q++, still, sizeof still);   // a finger's metacarpal keeps the palm's shape
  memcpy(q, l, sizeof l);
  memcpy(q[3], still, sizeof still);
}

// What a hand closes on: the knife (0: none) and the fingers already closed, which the thumb lies on.
typedef struct { const VKnife *kn; float fp[4][4][3]; int nf; } HandCtx;

// The first of a digit's bones from `first` on that is in something at the closures x, or -1.
static int digit_hit(const HandCtx *c, int f, const float open[4], const float goal[4], const float x[3], int first) {
  float p[4][3];
  digit_pose(f, open, goal, x, p, 0);
  for (int s = first; s < 3; s++) {
    float r = f < 0 ? thumb_r[s] : finger_r[s];
    for (int i = 0; i < 3; i++) {
      float t = 0.3f + 0.35f * (float)i, at[3] = { p[s][0] + (p[s + 1][0] - p[s][0]) * t, p[s][1] + (p[s + 1][1] - p[s][1]) * t, p[s][2] + (p[s + 1][2] - p[s][2]) * t };
      if (c->kn && knife_dist(c->kn, at) < r - HAND_CONTACT) return s;
      if (s > 0 && palm_dist_to(at, f < 0 ? palm_lo[1] : PALM_HOLLOW_Y) < r - 0.005f) return s;   // the first bone grows out of the palm
      if (f < 0) for (int g = 0; g < c->nf; g++) for (int b = 0; b < 3; b++)
        if (seg_dist(at, c->fp[g][b], c->fp[g][b + 1]) < r + finger_r[b] - 0.002f) return s;
    }
  }
  return -1;
}

// Closes a digit from its open pose toward its goal, all three joints together, until a bone touches
// something; the joints up to that bone stop there and the rest go on (the way a hand wraps a handle).
static void digit_close(const HandCtx *c, int f, const float open[4], const float goal[4], float p[4][3], float (*q)[4]) {
  float x[3] = { 0.0f, 0.0f, 0.0f }, cur = 0.0f;
  int first = 0;
  while (first < 3 && cur < 1.0f) {
    float next = fminf(cur + 0.125f, 1.0f), y[3];
    for (int j = 0; j < 3; j++) y[j] = j < first ? x[j] : next;
    int k = digit_hit(c, f, open, goal, y, first);
    if (k < 0) { cur = next; continue; }
    float lo = cur, hi = next;
    for (int i = 0; i < 4; i++) {
      float mid = 0.5f * (lo + hi);
      for (int j = first; j < 3; j++) y[j] = mid;
      int km = digit_hit(c, f, open, goal, y, first);
      if (km < 0) lo = mid; else { hi = mid; k = km; }
    }
    for (int j = first; j <= k; j++) x[j] = lo;
    first = k + 1;
    cur = lo;
  }
  for (int j = first; j < 3; j++) x[j] = cur;
  digit_pose(f, open, goal, x, p, q);
}

// A hand's 24 finger rotations: closed by `curl` (0 open, 1 and over a fist) around the knife kn (0: none), the
// fingers fanned `spread` degrees apart from each other on top of the open pose's splay.
// knife_hand = the hand the knife belongs to: its thumb opens to the side, out of the knife's plane.
// digit, posed: that share of the way from the closed goal to a key's own pose is what the digits close toward (a cross-fade into or out of a posed grip).
static void hand_close(float curl, float spread, int knife_hand, const VKnife *kn, const float digit[5][4], float posed, float q[VIEW_FINGERS][4]) {
  HandCtx c = { .kn = kn };
  float k = fminf(fmaxf(curl, 0.0f), 1.0f), goal[4], from[4];
  for (int f = 0; f < 4; f++) {
    memcpy(from, finger_open[f], sizeof from);
    from[3] += spread * (1.5f - (float)f);
    for (int i = 0; i < 4; i++) { goal[i] = from[i] + (finger_shut[i] - from[i]) * k; goal[i] += (digit[f + 1][i] - goal[i]) * posed; }
    digit_close(&c, f, from, goal, c.fp[f], q + 4 + 5 * f);
  }
  c.nf = 4;
  // Around the knife the thumb starts beside the grip, behind the guard, and closes across the grip's far side onto
  // the fingers; where a knife turning in the hand is in that start's way, it stays out to the side.
  static const float zero[3] = { 0.0f, 0.0f, 0.0f };
  int wrap = kn && digit_hit(&c, -1, thumb_beside, thumb_beside, zero, 0) < 0;
  const float *open = wrap ? thumb_beside : knife_hand ? thumb_out : thumb_open, *shut = wrap ? thumb_wrap : thumb_shut;
  float p[4][3];
  for (int i = 0; i < 4; i++) { goal[i] = open[i] + (shut[i] - open[i]) * k; goal[i] += (digit[0][i] - goal[i]) * posed; }
  digit_close(&c, -1, open, goal, p, q);
}

// The knife in the hand for a key's angles: the grip's middle on the grip point under the palm (ax of
// VIEW_PINCH out along the fingers, side toward the thumb), the blade at ang in the palm's plane and turned flip out of it, its
// flat to the palm (roll turns it about its length). Then it is moved out of the palm's side, as far as it must, until it is clear of the
// palm, the forearm (fa: toward the elbow, the hand's axes) and the open fingers: a knife turning in the
// hand rides under them instead of through them, and the fingers close on it where it is. Returns the m the
// forearm alone is in the knife's way with the knife on the palm (a bent wrist brings the forearm down onto the pommel).
// posed: 1 with a key's own pose in the hand (VKey.pose): the knife stays where the key has it.
static float knife_seat(float ang, float flip, float ax, float side, float roll, float drop, float posed, const float fa[3], VKnife *k) {
  // Points of the knife, in thousandths of its length: across the width, along from the pommel's back; and the part whose half thickness is around them.
  enum { K_BLADE, K_GRIP, K_GUARD, K_POMMEL };
  static const float part_t[4] = { KUNAI_HALF_T, KUNAI_GRIP_T, KUNAI_GUARD_T, KUNAI_POMMEL_T };
  static const short pt[][3] = {
    { 34, 0, K_POMMEL }, { -34, 0, K_POMMEL }, { 0, 0, K_POMMEL }, { 34, 58, K_POMMEL }, { -34, 58, K_POMMEL },
    { 30, 58, K_GRIP }, { -30, 58, K_GRIP }, { 30, 150, K_GRIP }, { -30, 150, K_GRIP }, { 30, 243, K_GRIP }, { -30, 243, K_GRIP }, { 30, 335, K_GRIP }, { -30, 335, K_GRIP },
    { 0, 105, K_GRIP }, { 0, 196, K_GRIP }, { 0, 290, K_GRIP },
    { 69, 351, K_GUARD }, { -69, 351, K_GUARD }, { 35, 351, K_GUARD }, { -35, 351, K_GUARD }, { 0, 351, K_GUARD },
    { 46, 367, K_BLADE }, { -46, 367, K_BLADE }, { 49, 480, K_BLADE }, { -49, 480, K_BLADE }, { 44, 640, K_BLADE }, { -44, 640, K_BLADE }, { 31, 800, K_BLADE }, { -31, 800, K_BLADE },
    { 13, 930, K_BLADE }, { -13, 930, K_BLADE }, { 0, 1000, K_BLADE }, { 0, 450, K_BLADE }, { 0, 560, K_BLADE }, { 0, 680, K_BLADE }, { 0, 800, K_BLADE }, { 0, 900, K_BLADE },
    { 25, 520, K_BLADE }, { -25, 520, K_BLADE }, { 22, 700, K_BLADE }, { -22, 700, K_BLADE },
  };
  float a = ang * DEG, fl = flip * DEG, sa = sinf(a), ca = cosf(a), sf = sinf(fl), cf = cosf(fl);
  *k = (VKnife){ { HAND_GRIP_X - ax * VIEW_PINCH, HAND_GRIP_Y - drop, HAND_GRIP_Z + side }, { -sa * cf, -sf, ca * cf }, { ca, 0.0f, sa }, { -sa * sf, cf, ca * sf } };
  if (roll != 0.0f) {   // about its own length
    float sr = sinf(roll * DEG), cr = cosf(roll * DEG);
    for (int i = 0; i < 3; i++) { float r = k->r[i], u = k->u[i]; k->r[i] = r * cr + u * sr; k->u[i] = u * cr - r * sr; }
  }
  if (posed >= 1.0f) return 0.0f;
  // The open hand's bones, as balls.
  float ball[5 * 3 * 3][4];
  static const float zero[3] = { 0.0f, 0.0f, 0.0f };
  for (int f = -1, n = 0; f < 4; f++) {
    float p[4][3];
    const float *open = f < 0 ? thumb_out : finger_open[f];
    digit_pose(f, open, open, zero, p, 0);
    for (int s = 0; s < 3; s++) for (int i = 0; i < 3; i++, n++) {
      float t = 0.3f + 0.35f * (float)i;
      for (int r = 0; r < 3; r++) ball[n][r] = p[s][r] + (p[s + 1][r] - p[s][r]) * t;
      ball[n][3] = f < 0 ? thumb_r[s] : finger_r[s];
    }
  }
  float arm = 0.0f;
  for (int it = 0; it < 6; it++) {
    float need = 0.0f;
    for (int i = 0; i < (int)(sizeof pt / sizeof pt[0]); i++) {
      float x = (float)pt[i][0] * 0.001f * VK_L, z = ((float)pt[i][1] * 0.001f - VK_REF) * VK_L, rad = part_t[pt[i][2]] * VK_L;
      float p[3] = { k->o[0] + k->r[0] * x + k->d[0] * z, k->o[1] + k->r[1] * x + k->d[1] * z, k->o[2] + k->r[2] * x + k->d[2] * z };
      need = fmaxf(need, rad - HAND_CONTACT - palm_dist(p));
      float s = fminf(fmaxf(p[0] * fa[0] + p[1] * fa[1] + p[2] * fa[2], 0.0f), 0.27f), v[3] = { p[0] - fa[0] * s, p[1] - fa[1] * s, p[2] - fa[2] * s };
      float in = rad + 0.026f + 0.07f * s - sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);   // [measured] the forearm: 0.026 m at the wrist, 0.045 m at the elbow
      need = fmaxf(need, in);
      if (!it) arm = fmaxf(arm, in);
    }
    // On edge the pommel's ring stands across the palm's plane: its rim clears the palm and the forearm too (flat it lies along them as the points above have it).
    static const short ring[][2] = { { 0, 0 }, { 56, 23 }, { -56, 23 }, { 78, 78 }, { -78, 78 }, { 56, 134 }, { -56, 134 }, { 0, 157 } };   // KUNAI_RING_OUT around KUNAI_RING_U, thousandths
    float on_edge = fminf(fabsf(roll) / 30.0f, 1.0f);
    for (int i = 0; on_edge > 0.0f && i < (int)(sizeof ring / sizeof ring[0]); i++) {
      float x = (float)ring[i][0] * 0.001f * VK_L, z = ((float)ring[i][1] * 0.001f - VK_REF) * VK_L, rad = KUNAI_POMMEL_T * VK_L;
      float p[3] = { k->o[0] + k->r[0] * x + k->d[0] * z, k->o[1] + k->r[1] * x + k->d[1] * z, k->o[2] + k->r[2] * x + k->d[2] * z };
      float s = fminf(fmaxf(p[0] * fa[0] + p[1] * fa[1] + p[2] * fa[2], 0.0f), 0.27f), v[3] = { p[0] - fa[0] * s, p[1] - fa[1] * s, p[2] - fa[2] * s };
      need = fmaxf(need, on_edge * fmaxf(rad - HAND_CONTACT - palm_dist(p), rad + 0.026f + 0.07f * s - sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2])));
    }
    // Beside the index finger the thumb is not in the knife's way: it closes onto it (the first 9 balls are the thumb's).
    for (int i = 0; i < 5 * 3 * 3; i++) need = fmaxf(need, (ball[i][3] - HAND_CONTACT - knife_dist(k, ball[i])) * (i < 9 ? fmaxf(1.0f - side / VIEW_SEAT_SIDE, 0.0f) : 1.0f));
    if (need <= 0.0f) break;
    k->o[1] -= need + 1e-4f;
  }
  return arm;
}

// The rotation whose columns are the unit axes x, y, z.
static void qbasis(const float x[3], const float y[3], const float z[3], float q[4]) {
  float tr = x[0] + y[1] + z[2];
  if (tr > 0.0f) { float s = sqrtf(tr + 1.0f) * 2.0f; q[3] = 0.25f * s; q[0] = (y[2] - z[1]) / s; q[1] = (z[0] - x[2]) / s; q[2] = (x[1] - y[0]) / s; }
  else if (x[0] > y[1] && x[0] > z[2]) { float s = sqrtf(1.0f + x[0] - y[1] - z[2]) * 2.0f; q[3] = (y[2] - z[1]) / s; q[0] = 0.25f * s; q[1] = (y[0] + x[1]) / s; q[2] = (z[0] + x[2]) / s; }
  else if (y[1] > z[2]) { float s = sqrtf(1.0f + y[1] - x[0] - z[2]) * 2.0f; q[3] = (z[0] - x[2]) / s; q[0] = (y[0] + x[1]) / s; q[1] = 0.25f * s; q[2] = (z[1] + y[2]) / s; }
  else { float s = sqrtf(1.0f + z[2] - x[0] - y[1]) * 2.0f; q[3] = (x[1] - y[0]) / s; q[0] = (z[0] + x[2]) / s; q[1] = (z[1] + y[2]) / s; q[2] = 0.25f * s; }
}

// The wrist of an arm with the upper arm joint at s, the elbow at e and the hand joint at w, the hand turned
// hq (any one frame). The forearm's rest is the thumb toward the shoulder; from it the hand is turned about
// the forearm (pronation, positive the palm turning down), then bent at the wrist (flexion toward the palm,
// deviation toward the thumb). a takes the three in degrees. With clamp, hq is brought inside the ranges and
// what is left of the wrist's bend is scaled by `keep` (1: all of it).
static void wrist_angles(const float s[3], const float e[3], const float w[3], float hq[4], float a[3], int clamp, float keep) {
  float f[3] = { w[0] - e[0], w[1] - e[1], w[2] - e[2] }, b[3] = { s[0] - e[0], s[1] - e[1], s[2] - e[2] };
  norm3(f);
  float bf = b[0] * f[0] + b[1] * f[1] + b[2] * f[2];
  for (int r = 0; r < 3; r++) b[r] -= bf * f[r];
  norm3(b);
  float x[3] = { -f[0], -f[1], -f[2] }, y[3] = { b[1] * x[2] - b[2] * x[1], b[2] * x[0] - b[0] * x[2], b[0] * x[1] - b[1] * x[0] }, q0[4], inv[4], rel[4];
  qbasis(x, y, b, q0);
  inv[0] = -q0[0]; inv[1] = -q0[1]; inv[2] = -q0[2]; inv[3] = q0[3];
  qmul(inv, hq, rel);
  if (rel[3] < 0.0f) for (int r = 0; r < 4; r++) rel[r] = -rel[r];
  float n = hypotf(rel[0], rel[3]), tw[4] = { 0.0f, 0.0f, 0.0f, 1.0f }, sw[4];
  if (n > 1e-6f) { tw[0] = rel[0] / n; tw[3] = rel[3] / n; }
  inv[0] = -tw[0]; inv[1] = 0.0f; inv[2] = 0.0f; inv[3] = tw[3];
  qmul(inv, rel, sw);
  float sn = hypotf(sw[1], sw[2]), th = 2.0f * atan2f(sn, sw[3]), ay = sn > 1e-6f ? sw[1] / sn : 0.0f, az = sn > 1e-6f ? sw[2] / sn : 1.0f;
  a[0] = 2.0f * atan2f(tw[0], tw[3]) / DEG;
  a[1] = th * az / DEG;
  a[2] = th * ay / DEG;
  if (!clamp) return;
  a[0] = fminf(fmaxf(a[0], -LIM_SUPINATE), LIM_PRONATE);
  float lf = a[1] > 0.0f ? LIM_WRIST_FLEX : LIM_WRIST_EXT, ld = a[2] > 0.0f ? LIM_WRIST_RADIAL : LIM_WRIST_ULNAR;
  float over = sqrtf(a[1] * a[1] / (lf * lf) + a[2] * a[2] / (ld * ld));
  if (over > 1.0f) { a[1] /= over; a[2] /= over; }
  a[1] *= keep; a[2] *= keep;
  float ht = 0.5f * a[0] * DEG, bend = hypotf(a[1], a[2]), hb = 0.5f * bend * DEG, sb = bend > 1e-6f ? sinf(hb) / bend : 0.0f;
  const float t2[4] = { sinf(ht), 0.0f, 0.0f, cosf(ht) }, s2[4] = { 0.0f, a[2] * sb, a[1] * sb, cosf(hb) };
  qmul(q0, t2, rel);
  qmul(rel, s2, hq);
}

// An arm's 27 local rotations for a target. The hand joint follows from the grip point; the upper arm and
// the forearm reach it by two-bone IK with the elbow toward VIEW_POLE (out of reach the arm is straight
// toward it at KNIFE_REACH). A hand the key turns past the wrist's range is turned back into it about the
// grip point (wrist_angles); the keys are set so that this does nothing (view_check.c lists the turn).
// The forearm takes VIEW_TWIST of the hand's turn about its line. The fingers close on the knife
// (hand_close). fwd, side: m the model stands ahead of the eye and to its right. The shoulder's parents
// keep the T-pose. kn (the right arm) takes the knife in the hand's axes; grip: the fingers close on it.
static void view_solve(const VArm *v, int left, float fwd, float side, float q[VIEW_ARM][4], VKnife *kn, int grip) {
  // A held pose (the idle, an aim or a charge held) asks for the same arm every frame: the last answer is kept.
  static struct { VArm v; float fwd, side, turn, q[VIEW_ARM][4]; VKnife kn; int grip, on; } memo[2];
  if (memo[left].on && memo[left].fwd == fwd && memo[left].side == side && memo[left].grip == grip && memcmp(&memo[left].v, v, sizeof *v) == 0) {
    memcpy(q, memo[left].q, sizeof memo[left].q);
    if (kn) *kn = memo[left].kn;
    rig.view_turn[left] = memo[left].turn;
    return;
  }
  int ua = left ? VIEW_LEFT_ARM : SOMA77_RIGHT_SHOULDER + 1;
  float sx = left ? -1.0f : 1.0f;
  float s[3] = { 0.0f, 0.0f, 0.0f }, oe[3], ow[3], gv[3], t[3], hq[4], pole[3], e[3] = { 0.0f, 0.0f, 0.0f }, w[3] = { 0.0f, 0.0f, 0.0f }, wa[3];
  static const float zero[3] = { 0.0f, 0.0f, 0.0f };
  for (int j = ua; j >= 0; j = soma77_parent[j]) for (int r = 0; r < 3; r++) s[r] += soma77_offset[j * 3 + r];
  memcpy(oe, soma77_offset + (ua + 1) * 3, sizeof oe);
  memcpy(ow, soma77_offset + (ua + 2) * 3, sizeof ow);
  s[0] *= sx; oe[0] *= sx; ow[0] *= sx;
  float l1 = norm3(oe), l2 = norm3(ow);
  const float gl[3] = { HAND_GRIP_X - v->ax * VIEW_PINCH, HAND_GRIP_Y - v->drop, HAND_GRIP_Z + v->side };
  // With the knife in the hand the wrist bends only as far as the forearm stays clear of the knife (the pommel
  // at the heel of the hand meets the forearm when the wrist flexes): the bend is scaled down to where they touch.
  float bend = 1.0f, lo = 0.0f, hi = 1.0f, fa[3] = { 1.0f, 0.0f, 0.0f }, inv[4];
  for (int it = 0; ; it++) {
    memcpy(hq, v->hq, sizeof hq);
    for (int pass = 0; pass < 3; pass++) {
      qrot(hq, gl, gv);
      t[0] = v->a[0] - gv[0] - s[0] + (left ? -side : side);
      t[1] = v->a[1] + VIEW_EYE_Y - gv[1] - s[1];
      t[2] = v->a[2] + VIEW_EYE_Z - fwd - gv[2] - s[2];
      float dist = fminf(fmaxf(norm3(t), sqrtf(l1 * l1 + l2 * l2 + 2.0f * l1 * l2 * cosf(LIM_ELBOW * DEG)) + 1e-3f), (l1 + l2) * KNIFE_REACH);
      const float p0[3] = { -VIEW_POLE_X, VIEW_POLE_Y, VIEW_POLE_Z };
      float along = p0[0] * t[0] + p0[1] * t[1] + p0[2] * t[2];
      for (int r = 0; r < 3; r++) pole[r] = p0[r] - along * t[r];
      norm3(pole);
      const float sw = sinf(v->swv * DEG), cw = cosf(v->swv * DEG), sd[3] = { t[1] * pole[2] - t[2] * pole[1], t[2] * pole[0] - t[0] * pole[2], t[0] * pole[1] - t[1] * pole[0] };
      for (int r = 0; r < 3; r++) pole[r] = pole[r] * cw + sd[r] * sw;
      float a = (l1 * l1 - l2 * l2 + dist * dist) / (2.0f * dist), h = sqrtf(fmaxf(l1 * l1 - a * a, 0.0f));
      for (int r = 0; r < 3; r++) { e[r] = t[r] * a + pole[r] * h; w[r] = t[r] * dist; }
      wrist_angles(zero, e, w, hq, wa, 1, bend);
    }
    if (!kn) break;
    // The forearm's line in the hand's axes, toward the elbow.
    const float back[3] = { e[0] - w[0], e[1] - w[1], e[2] - w[2] };
    inv[0] = -hq[0]; inv[1] = -hq[1]; inv[2] = -hq[2]; inv[3] = hq[3];
    qrot(inv, back, fa);
    norm3(fa);
    float in = knife_seat(v->ang, v->flip, v->ax, v->side, v->roll, v->drop, v->pose, fa, kn);
    if (!grip || it == VIEW_BEND_STEPS || (!it && in <= 0.0f)) break;
    if (in > 0.0f) hi = bend; else lo = bend;
    bend = it == VIEW_BEND_STEPS - 1 ? lo : 0.5f * (lo + hi);
  }
  rig.view_turn[left] = 2.0f * acosf(fminf(fabsf(hq[0] * v->hq[0] + hq[1] * v->hq[1] + hq[2] * v->hq[2] + hq[3] * v->hq[3]), 1.0f)) / DEG;
  float ue[3] = { e[0], e[1], e[2] }, fe[3] = { w[0] - e[0], w[1] - e[1], w[2] - e[2] }, f1[3], d2[4], gf[4], rel[4];
  norm3(ue); norm3(fe);
  qarc(oe, ue, q[0]);
  qrot(q[0], ow, f1);
  qarc(f1, fe, d2);
  qmul(d2, q[0], gf);
  // The hand's turn from the forearm, split: the part about the forearm's own line (ow) goes to the forearm.
  inv[0] = -gf[0]; inv[1] = -gf[1]; inv[2] = -gf[2]; inv[3] = gf[3];
  qmul(inv, hq, rel);
  if (rel[3] < 0.0f) for (int r = 0; r < 4; r++) rel[r] = -rel[r];
  float pr = rel[0] * ow[0] + rel[1] * ow[1] + rel[2] * ow[2], half = atan2f(pr, rel[3]) * VIEW_TWIST;
  float sh = sinf(half), tw[4] = { ow[0] * sh, ow[1] * sh, ow[2] * sh, cosf(half) };
  qmul(gf, tw, gf);
  inv[0] = -q[0][0]; inv[1] = -q[0][1]; inv[2] = -q[0][2]; inv[3] = q[0][3];
  qmul(inv, gf, q[1]);
  inv[0] = -gf[0]; inv[1] = -gf[1]; inv[2] = -gf[2]; inv[3] = gf[3];
  qmul(inv, hq, q[2]);
  if (v->pose < 1.0f) hand_close(v->curl, v->spread, !left, grip ? kn : 0, v->digit, v->pose, q + 3);
  else {
    static const float full[3] = { 1.0f, 1.0f, 1.0f };
    float p[4][3];
    for (int f = -1; f < 4; f++) digit_pose(f, v->digit[f + 1], v->digit[f + 1], full, p, q + (f < 0 ? 3 : 7 + 5 * f));
  }
  if (left) for (int i = 0; i < VIEW_ARM; i++) { q[i][1] = -q[i][1]; q[i][2] = -q[i][2]; }
  memo[left].v = *v; memo[left].fwd = fwd; memo[left].side = side; memo[left].grip = grip; memo[left].turn = rig.view_turn[left]; memo[left].on = 1;
  memcpy(memo[left].q, q, sizeof memo[left].q);
  if (kn) memo[left].kn = *kn;
}

static void view_start(int clip, float t) {
  if (rig.view_clip >= 0) {
    memcpy(rig.view_from, rig.view_cur, sizeof rig.view_from);
    rig.view_blend = 0.0f;
    rig.view_fade = view_clip[clip].fade;
  }
  rig.view_clip = clip;
  rig.view_ct = t;
}

void player_rig_view_debug(int clip, float t) { rig.view_dbg = clip; rig.view_dbg_t = t; }

void player_rig_view(Vector3 eye, Vector3 right, Vector3 up, Vector3 fwd, float t, float move, float tan_v, int mode, float mode_u, int held, Vector3 v[4]) {
  float dt = fminf(fmaxf(t - rig.view_t, 0.0f), 0.1f);
  rig.view_t = t;
  // The clip. The game's knife state starts one; a swipe, a stab, a cancel and a draw then play to their end.
  int fresh = mode != rig.view_mode || mode_u < rig.view_u, c = rig.view_clip;
  rig.view_ct += dt;
  rig.view_blend += dt;
  rig.view_chain_t += dt;
  if (c < 0) view_start(VC_DRAW, 0.0f);
  else if (mode == RIG_VIEW_SWIPE && fresh) {
    rig.view_chain = rig.view_chain_t < VIEW_CHAIN ? rig.view_chain + 1 : 0;
    rig.view_chain_t = 0.0f;
    view_start(rig.view_chain == 0 ? VC_SWIPE_LR : (rig.view_chain & 1) ? VC_SWIPE_RL : VC_SWIPE_UP, mode_u);
  }
  else if (mode == RIG_VIEW_STAB && fresh) view_start(VC_STAB, mode_u);
  else if (mode == RIG_VIEW_THROWN && fresh) view_start(VC_THROW, mode_u);
  else if (mode == RIG_VIEW_AIM && c != VC_AIM) view_start(VC_AIM, 0.0f);
  else if (mode == RIG_VIEW_CHARGE && c != VC_CHARGE) view_start(VC_CHARGE, 0.0f);
  else if (mode == RIG_VIEW_HOLSTER && c != VC_HOLSTER) view_start(VC_HOLSTER, 0.0f);
  else if (mode == RIG_VIEW_CATCH) {
    if (rig.view_mode != RIG_VIEW_CATCH) view_start(VC_DRAW, 0.0f);
    { float cu = fminf(fmaxf(mode_u, 0.0f), 1.0f); rig.view_ct = VIEW_CATCH_T * cu * cu * cu; }   // the hand comes up over the last third of the flight
  }
  else if (mode == RIG_VIEW_IDLE) {
    if (c == VC_AIM) view_start(VC_CANCEL, 0.0f);
    else if (c == VC_HOLSTER) view_start(VC_DRAW, 0.0f);
    else if (c == VC_THROW) view_start(VC_DRAW, VIEW_CATCH_T);
    else if (c == VC_CHARGE) view_start(VC_IDLE, 0.0f);
  }
  rig.view_mode = mode;
  rig.view_u = mode_u;
  c = rig.view_clip;
  if (view_clip[c].to_idle && rig.view_ct >= view_clip[c].k[0][view_clip[c].n[0] - 1].t) {
    // The clip's last keys are the idle's: no cross-fade.
    rig.view_clip = c = VC_IDLE;
    rig.view_ct = 0.0f;
  }
  float ct = rig.view_ct;
  if (rig.view_dbg >= 0) { c = rig.view_dbg; ct = rig.view_dbg_t; rig.view_blend = 1.0f; held = c != VC_THROW || ct < KNIFE_RELEASE; }
  VArm arm[2];
  int hide[2];
  for (int a = 0; a < 2; a++) {
    hide[a] = view_track(view_clip[c].k[a], view_clip[c].n[a], a, ct, &arm[a]);
    if (rig.view_blend < rig.view_fade) {
      hide[a] &= rig.view_hid[a];
      float k = rig.view_blend / rig.view_fade;
      VArm from = rig.view_from[a];
      // The knife is the same turned over and pointing the other way; a whole turn in the palm is no turn.
      if (fabsf(arm[a].flip - from.flip) > 90.0f) { from.flip += arm[a].flip > from.flip ? 180.0f : -180.0f; from.ang += 180.0f; }
      from.ang += 360.0f * roundf((arm[a].ang - from.ang) / 360.0f);
      from.roll += 360.0f * roundf((arm[a].roll - from.roll) / 360.0f);
      // A turn of about half round can go either way: it goes the way that takes the blade past the finger tips, not under the wrist.
      if (fabsf(arm[a].ang - from.ang) > 120.0f) {
        float other = from.ang + (arm[a].ang > from.ang ? 360.0f : -360.0f);
        if (sinf(0.5f * (other + arm[a].ang) * DEG) > sinf(0.5f * (from.ang + arm[a].ang) * DEG)) from.ang = other;
      }
      // The knife going between the fist's grip and the aim's pinch beside the index finger passes that finger: the fingers open for it halfway.
      float ks = k * k * (3.0f - 2.0f * k), seat = fminf(fabsf(arm[a].side - from.side) / VIEW_SEAT_SIDE, 1.0f);
      // Between two posed grips that hold the knife unlike each other the digits close on it where it passes, as between any other two.
      int unlike = fabsf(arm[a].ang - from.ang) + fabsf(arm[a].flip - from.flip) + fabsf(arm[a].roll - from.roll) > 10.0f || fabsf(arm[a].drop - from.drop) > 0.01f;
      view_mix(&from, &arm[a], ks, &arm[a]);
      if (unlike) arm[a].pose = fminf(arm[a].pose, 0.999f);
      if (seat > 0.0f) arm[a].curl = fminf(arm[a].curl, 1.0f - VIEW_SEAT_OPEN * seat * 4.0f * ks * (1.0f - ks));
    }
    else rig.view_hid[a] = hide[a];
    rig.view_cur[a] = arm[a];
  }
  rig.view_hide[0] = hide[0]; rig.view_hide[1] = hide[1];
  float (*lq)[VIEW_ARM][4] = rig.view_lq, lean = VIEW_FWD + arm[0].lunge;
  // The fingers close on the knife while the hand has it, and ahead of a catch, so they are in place when it lands.
  rig.view_grip = held || mode == RIG_VIEW_CATCH;
  view_solve(&arm[0], 0, lean, arm[0].shift, lq[1], &rig.view_kn, rig.view_grip);

  // World = view * model: the model's +x (the body's left) onto the view's left, its eye point onto the eye.
  // The sway is in m at the world's field of view; the squash (below) would widen it.
  const float r[3] = { right.x, right.y, right.z }, u[3] = { up.x, up.y, up.z }, f[3] = { fwd.x, fwd.y, fwd.z }, e[3] = { eye.x, eye.y, eye.z };
  float sq = tan_v / VIEW_TANV;
  float a = move / sq, ph = 2.0f * PI * VIEW_SWAY_HZ * t;
  float ox = a * VIEW_SWAY_X * sinf(ph);
  float oy = a * VIEW_SWAY_Y * sinf(2.0f * ph) + VIEW_BREATH / sq * sinf(2.0f * PI * VIEW_BREATH_HZ * t) - VIEW_EYE_Y;
  if (rig.view_dbg >= 0) { ox = 0.0f; oy = -VIEW_EYE_Y; }
  float w[12], g[SOMA77_NJ][12];
  for (int i = 0; i < 3; i++) {
    w[4 * i] = -r[i]; w[4 * i + 1] = u[i]; w[4 * i + 2] = f[i];
    w[4 * i + 3] = e[i] + r[i] * (ox + arm[0].shift) + u[i] * oy + f[i] * (lean - VIEW_EYE_Z);
  }
  static const float still[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
  // The left arm yields to the knife: where a clip (or a cross-fade between two) would put it in the knife's
  // way, its hand is moved away from the knife, as far as it must, and solved again.
  for (int pass = 0; ; pass++) {
    view_solve(&arm[1], 1, lean, arm[0].shift, lq[0], 0, 0);
    for (int j = 0; j < SOMA77_NJ; j++) {
      int p = soma77_parent[j], la = j - VIEW_LEFT_ARM, ra = j - SOMA77_RIGHT_SHOULDER - 1;
      float l[12];
      local34(la >= 0 && la < VIEW_ARM ? lq[0][la] : ra >= 0 && ra < VIEW_ARM ? lq[1][ra] : still, soma77_offset + j * 3, l);
      if (p >= 0) mul34(g[p], l, g[j]); else mul34(w, l, g[j]);
    }
    if (pass == VIEW_YIELD_PASSES || !held || hide[0] || hide[1]) break;
    const float *hr = g[SOMA77_RIGHT_SHOULDER + 3];
    float need = 0.0f, at[3] = { 0.0f, 0.0f, 0.0f };
    for (int j = VIEW_LEFT_ARM + 1; j < VIEW_LEFT_ARM + VIEW_ARM; j++) for (int k = 0; k < 3; k++) {
      // A joint of the left arm and two points on the bone to it; the forearm and the hand are thicker than a finger.
      int par = soma77_parent[j];
      float t = (float)k / 3.0f, d[3], l[3];
      float rad = j == VIEW_LEFT_ARM + 1 ? 0.045f : j == VIEW_LEFT_ARM + 2 ? 0.034f + 0.03f * t : par == VIEW_LEFT_ARM + 2 ? 0.028f : soma77_parent[par] == VIEW_LEFT_ARM + 2 ? 0.018f : 0.011f;   // [measured] the mesh around the left arm's bones
      for (int i = 0; i < 3; i++) d[i] = g[j][4 * i + 3] + (g[par][4 * i + 3] - g[j][4 * i + 3]) * t - hr[4 * i + 3];
      for (int i = 0; i < 3; i++) l[i] = hr[i] * d[0] + hr[4 + i] * d[1] + hr[8 + i] * d[2];
      if (j == VIEW_LEFT_ARM + 1 && k) continue;   // the upper arm is not in reach
      float in = rad + VIEW_YIELD_CLEAR - knife_dist(&rig.view_kn, l);
      if (in > need) { need = in; memcpy(at, l, sizeof at); }
    }
    if (need <= 0.0f) break;
    // Out of the knife the shortest way: along the distance's slope at the deepest point, turned from the right hand's axes to the view's.
    float gr[3], gw[3], d0 = knife_dist(&rig.view_kn, at);
    for (int i = 0; i < 3; i++) { float q[3] = { at[0], at[1], at[2] }; q[i] += 1e-3f; gr[i] = knife_dist(&rig.view_kn, q) - d0; }
    if (norm3(gr) < 1e-6f) { gr[0] = 0.0f; gr[1] = -1.0f; gr[2] = 0.0f; }
    for (int i = 0; i < 3; i++) gw[i] = hr[4 * i] * gr[0] + hr[4 * i + 1] * gr[1] + hr[4 * i + 2] * gr[2];
    arm[1].a[0] += 1.5f * need * (gw[0] * r[0] + gw[1] * r[1] + gw[2] * r[2]);
    arm[1].a[1] += 1.5f * need * (gw[0] * u[0] + gw[1] * u[1] + gw[2] * u[2]);
    arm[1].a[2] += 1.5f * need * (gw[0] * f[0] + gw[1] * f[1] + gw[2] * f[2]);
  }
  for (int j = 0; j < SOMA77_NJ; j++) mul34(g[j], soma77_inv_bind + j * 12, rig.view_bone[j]);
  // The eye is inside the head: everything but the two arms shrinks to a point at the chest joint, behind the view;
  // so does an arm that is out of the frame.
  for (int j = 0; j < SOMA77_NJ; j++) {
    if (j >= VIEW_LEFT_ARM - 1 && j < SOMA77_RIGHT_SHOULDER + 1 + VIEW_ARM && !hide[j < SOMA77_RIGHT_SHOULDER]) continue;
    memset(rig.view_bone[j], 0, sizeof rig.view_bone[j]);
    for (int i = 0; i < 3; i++) rig.view_bone[j][4 * i + 3] = g[3][4 * i + 3];
  }
  // The view model's own field of view: everything is drawn sq times wider and higher about the view's axis,
  // which is what a camera with tan_v / sq would show. The mesh takes it as its model matrix (the shading
  // keeps the true shape), the knife as its columns.
  float L[3][3];
  for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) L[i][j] = (i == j ? 1.0f : 0.0f) + (sq - 1.0f) * (r[i] * r[j] + u[i] * u[j]);
  rig.view_squash = (Matrix){ L[0][0], L[0][1], L[0][2], e[0] - (L[0][0] * e[0] + L[0][1] * e[1] + L[0][2] * e[2]),
                              L[1][0], L[1][1], L[1][2], e[1] - (L[1][0] * e[0] + L[1][1] * e[1] + L[1][2] * e[2]),
                              L[2][0], L[2][1], L[2][2], e[2] - (L[2][0] * e[0] + L[2][1] * e[1] + L[2][2] * e[2]),
                              0.0f, 0.0f, 0.0f, 1.0f };
  // The knife in the right hand (knife_seat). v = the tip, then the columns d, r, u.
  const float *hm = g[SOMA77_RIGHT_SHOULDER + 3];
  const VKnife *kn = &rig.view_kn;
  const float ks = VIEW_KNIFE_SCALE, tip = (1.0f - VK_REF) * VK_L;
  const float kl[4][3] = { { kn->o[0] + kn->d[0] * tip, kn->o[1] + kn->d[1] * tip, kn->o[2] + kn->d[2] * tip },
                           { kn->d[0] * ks, kn->d[1] * ks, kn->d[2] * ks }, { kn->r[0] * ks, kn->r[1] * ks, kn->r[2] * ks }, { kn->u[0] * ks, kn->u[1] * ks, kn->u[2] * ks } };
  for (int i = 0; i < 4; i++) {
    float p[3], o[3];
    for (int k = 0; k < 3; k++) p[k] = hm[4 * k] * kl[i][0] + hm[4 * k + 1] * kl[i][1] + hm[4 * k + 2] * kl[i][2] + (i ? 0.0f : hm[4 * k + 3] - e[k]);
    for (int k = 0; k < 3; k++) o[k] = L[k][0] * p[0] + L[k][1] * p[1] + L[k][2] * p[2] + (i ? 0.0f : e[k]);
    v[i] = i && (hide[0] || (rig.view_dbg >= 0 && !held)) ? (Vector3){ 0.0f, 0.0f, 0.0f } : (Vector3){ o[0], o[1], o[2] };
  }
  // The release: the first frame the hand no longer has the knife. The flight starts from the knife as this frame's hand holds it.
  if (rig.view_held && !held && mode == RIG_VIEW_THROWN && !hide[0]) {
    memcpy(rig.view_rel, v, sizeof rig.view_rel);
    rig.view_rel_t = t;
    rig.view_rel_on = 2;
  }
  if (held) rig.view_rel_on = 0;
  rig.view_held = held;
}

// The thrown knife as first person draws it: the game's flight (v: its tip, then its unit columns d, r, u),
// started from the knife in the view model's hand on the frame of the release and joining the game's line
// over VIEW_RELEASE_BLEND. 0 and v untouched without a release in first person.
int player_rig_view_thrown(Vector3 v[4]) {
  if (!rig.view_rel_on) return 0;
  if (rig.view_rel_on == 2) { rig.view_rel_off = Vector3Subtract(rig.view_rel[0], v[0]); rig.view_rel_on = 1; }
  float k = fminf((rig.view_t - rig.view_rel_t) / VIEW_RELEASE_BLEND, 1.0f), size = Vector3Length(rig.view_rel[1]);
  k = k * k * (3.0f - 2.0f * k);
  v[0] = Vector3Add(v[0], Vector3Scale(rig.view_rel_off, 1.0f - k));
  Vector3 d = Vector3Normalize(Vector3Lerp(Vector3Scale(rig.view_rel[1], 1.0f / size), v[1], k));
  Vector3 u = Vector3Lerp(Vector3Normalize(rig.view_rel[3]), v[3], k);
  Vector3 r = Vector3Normalize(Vector3CrossProduct(u, d));
  size += (1.0f - size) * k;
  v[1] = Vector3Scale(d, size);
  v[2] = Vector3Scale(r, size);
  v[3] = Vector3Scale(Vector3CrossProduct(d, r), size);
  return 1;
}

// The view's knife mode and its clock from the game's knife: see player_rig_view.
int player_rig_view_mode(const Knife *k, float beat, float tick_dt, float accum, int aim, int holster, float *u) {
  *u = k->t + accum;
  if (holster) return RIG_VIEW_HOLSTER;
  if (!k->held) {
    if (k->state == KNIFE_FLYING || k->state == KNIFE_STUCK) { *u = KNIFE_RELEASE + k->t + accum; return RIG_VIEW_THROWN; }
    // Flying back; on the tick it lands the game has it back but not yet in the hand: the catch holds its end.
    *u = k->state == KNIFE_RETURNING ? (k->t - tick_dt + accum - k->ret_t0) / (k->back - k->ret_t0) : 1.0f;
    return RIG_VIEW_CATCH;
  }
  if (k->throw_t > 0.0f) { *u = fminf(k->throw_t + accum, KNIFE_RELEASE); return RIG_VIEW_THROWN; }
  if (k->melee && k->t < (k->melee == 1 ? 0.25f : 0.5f) * beat) return k->melee == 1 ? RIG_VIEW_SWIPE : RIG_VIEW_STAB;
  if (k->state == KNIFE_READY && aim) return RIG_VIEW_AIM;
  if (k->state == KNIFE_READY && k->hold_t > VIEW_CHARGE_AFTER) return RIG_VIEW_CHARGE;
  return RIG_VIEW_IDLE;
}

void player_rig_view_draw(const Scene *s) {
  if (rig.view_clip < 0) return;
  Color body = rig.mat.maps[MATERIAL_MAP_DIFFUSE].color;
  rig.mat.maps[MATERIAL_MAP_DIFFUSE].color = (Color){ 168, 124, 100, 255 };   // [chosen] skin: the view shows bare arms
  rig_draw(s, rig.view_bone, rig.view_squash);
  rig.mat.maps[MATERIAL_MAP_DIFFUSE].color = body;
}
