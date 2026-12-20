// player_rig.c
// The player's body: the SOMA xlo mesh on the 77 joints of SOMASkeleton77, skinned on the GPU.
// The pose is the T-pose (identity local rotations), a baked Kimodo clip, or what a small state
// machine picks from the movement state (see live_pose). Movement and collision do not read it.
// Shadow rays do: the same pose is skinned on the CPU into a small tree that trace.fs walks (see
// player_rig_pose).
#include "game.h"
#include "rlgl.h"
#include "soma77_data.h"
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
  Mesh mesh;
  Material mat;
  int bone_loc, light_loc;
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
} rig = { .traced = -1, .mode = -1, .kn = -1 };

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
  rig.light_loc = GetShaderLocation(rig.mat.shader, "u_light");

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
  if (mode == RIG_LIVE) { shown = rig.cur; knife_layer(mv, w, dt, &shown); ps = &shown; }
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

void player_rig_draw(const float light[3]) {
  SetShaderValueV(rig.mat.shader, rig.bone_loc, rig.bone, SHADER_UNIFORM_VEC4, SOMA77_NJ * 3);
  SetShaderValue(rig.mat.shader, rig.light_loc, light, SHADER_UNIFORM_VEC3);
  DrawMesh(rig.mesh, rig.mat, MatrixIdentity());
}
