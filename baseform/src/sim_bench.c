// sim_bench.c
// Headless movement-simulation benchmark and replay. Loads a scene with the same
// generator and triangle collision grid the game uses, then feeds a fixed scripted
// input log straight to move_tick at tick_dt (default 128 Hz). No window, no GPU, no raylib runtime.
//
//   sim_bench --preset 2 --runs 20 --ticks 20000           # timing mode
//   sim_bench --preset 2 --ticks 4000 --hash                # per-tick state dump (31.25 s at 128 Hz)
//   sim_bench --preset 2 --ticks 2000 --hash --hz 64        # the same 31.25 s at the old rate
//
// The script is one 2000-tick loop: walk up the centre ramp, return, run to the
// wall-jump wall, chain wall jumps, cross to the mantle ledges and climb them, then
// strafe-hop. The log repeats every 2000 steps of 1/64 s (31.25 s) when --ticks is larger.
#include "game.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#else
#include <time.h>
// The gameplay sources are compiled unchanged, so their unused input-sampling path
// still names these. sim_bench never calls sample_input().
float GetFrameTime(void) { return 0.0f; }
int GetScreenWidth(void) { return 0; }
int GetScreenHeight(void) { return 0; }
bool IsKeyDown(int key) { (void)key; return false; }
bool IsKeyPressed(int key) { (void)key; return false; }
bool IsKeyReleased(int key) { (void)key; return false; }
bool IsMouseButtonPressed(int button) { (void)button; return false; }
bool IsMouseButtonDown(int button) { (void)button; return false; }
#endif

#define SCRIPT_PERIOD 2000

// Fixed input log. Only key bits; yaw stays 0 (spawn facing -z) like a run with no
// mouse input, so every build replays the same commands. The log is written in 1/64 s steps, so
// the same keys land at the same seconds at any tick rate: a tick maps to the 64 Hz step it falls in.
static enum KEYBINDS script_down(int tick) {
  int t = (int)((double)tick * (double)g.params.tick_dt * 64.0);
  t %= SCRIPT_PERIOD;
  enum KEYBINDS d = 0;
  if (t < 240) {
    d = BIND_FORWARD;                                   // walk, climb the 30 degree ramp
  } else if (t < 480) {
    d = BIND_BACK;                                      // walk back toward the spawn
  } else if (t < 730) {
    d = BIND_RIGHT;                                     // run to the x = 30 wall
  } else if (t < 960) {
    d = BIND_RIGHT;                                     // wall jumps: Space pulsed every 24 ticks
    if (((t - 730) / 24) % 2 == 0) d |= BIND_JUMP;
  } else if (t < 1040) {
    d = BIND_BACK;                                      // line up with the mantle ledges
  } else if (t < 1440) {
    d = BIND_LEFT;                                      // run to the ledge column at x = -24
  } else if (t < 1720) {
    d = BIND_FORWARD | BIND_JUMP;                       // mantle chain up the 1..4.5 m ledges
  } else {
    d = BIND_FORWARD | BIND_RIGHT;                      // strafe-hop across the course
    if (((t - 1720) / 24) % 2 == 0) d |= BIND_JUMP;
  }
  return d;
}

static void setup(Scene *s, int preset) {
  s->spec = DEFAULT_SCENE_PRESETS[preset];
  generate_world(s);
  collide_build(s);
}

// Fresh-load movement state: the same values load_scene_preset() writes, plus a zeroed
// tick/accumulator so every run starts on tick 0.
static void reset_state(Scene *s) {
  const MoveParams *p = &s->params;
  Player *pl = &s->player;
  pl->feet = (Vector3){ 0.0f, 0.0f, 0.0f };
  pl->vel = (Vector3){ 0.0f, 0.0f, 0.0f };
  pl->eye_h = p->stand_eye_h;
  pl->yaw = 0.0f;
  pl->pitch = 0.10f;
  pl->prev_eye = eye_of(pl);
  s->move = (MoveState){ .mode = MODE_WALK, .grounded = 1, .stamina = p->stamina_max };
  s->dash = (Dash){ 0 };
  s->air = (Air){ .last_crouch_tick = -100000 };
  s->slide = (Slide){ 0 };
  s->mantle = (Mantle){ 0 };
  s->pads.lock = 0;
}

static double now_us(void) {
#ifdef __EMSCRIPTEN__
  return emscripten_get_now() * 1000.0;
#else
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (double)ts.tv_sec * 1e6 + (double)ts.tv_nsec * 1e-3;
#endif
}

static uint32_t fbits(float f) {
  uint32_t u;
  memcpy(&u, &f, sizeof u);
  return u;
}

static uint64_t fnv(uint64_t h, uint32_t v) {
  h ^= (uint64_t)v;
  h *= 1099511628211ull;
  return h;
}

static int cmp_double(const void *a, const void *b) {
  double x = *(const double *)a, y = *(const double *)b;
  return x < y ? -1 : x > y;
}

// One pass of the fixed script. Returns the final combined state hash.
static uint64_t run_ticks(Scene *s, int ticks, int hash) {
  uint64_t h = 1469598103934665603ull;
  enum KEYBINDS prev = 0;
  int ev_wall = 0, ev_air = 0, ev_mantle = 0, ev_land = 0;
  float max_hs = 0.0f, max_y = 0.0f;
  for (int i = 0; i < ticks; i++) {
    enum KEYBINDS down = script_down(i);
    enum KEYBINDS pressed = down & ~prev;
    prev = down;
    int pw = s->air.wall_jumps, pa = s->air.jumps, pmode = (int)s->move.mode, pg = s->move.grounded;
    move_tick(s, down, pressed);
    if (!hash) continue;
    const Player *pl = &s->player;
    const MoveState *m = &s->move;
    // Cumulative exercise evidence for the fixed log: air counters reset on landing, so
    // count their upward steps instead of reading the end state.
    if (s->air.wall_jumps > pw) ev_wall += s->air.wall_jumps - pw;
    if (s->air.jumps > pa) ev_air += s->air.jumps - pa;
    if (m->mode == MODE_MANTLE && pmode != MODE_MANTLE) ev_mantle++;
    if (m->grounded && !pg) ev_land++;
    float hs = sqrtf(pl->vel.x * pl->vel.x + pl->vel.z * pl->vel.z);
    if (hs > max_hs) max_hs = hs;
    if (pl->feet.y > max_y) max_y = pl->feet.y;
    uint32_t v[10];
    v[0] = fbits(pl->feet.x); v[1] = fbits(pl->feet.y); v[2] = fbits(pl->feet.z);
    v[3] = fbits(pl->vel.x);  v[4] = fbits(pl->vel.y);  v[5] = fbits(pl->vel.z);
    v[6] = fbits(pl->eye_h);  v[7] = fbits(pl->yaw);    v[8] = fbits(pl->pitch);
    v[9] = fbits(m->stamina);
    int flags = (m->grounded ? 1 : 0) | ((int)m->mode << 1) | (m->crouching ? 4 : 0) |
                (m->sliding ? 8 : 0) | (m->crouch_stored ? 16 : 0) |
                (s->dash.active ? 32 : 0) | (s->dash.ground ? 64 : 0) | (s->dash.jump_locked ? 128 : 0);
    uint32_t ints[10];
    ints[0] = (uint32_t)flags;
    ints[1] = (uint32_t)m->tick;
    ints[2] = (uint32_t)s->air.jumps;
    ints[3] = (uint32_t)s->air.dashes;
    ints[4] = (uint32_t)s->air.wall_jumps;
    ints[5] = (uint32_t)s->air.down_dashes;
    ints[6] = (uint32_t)s->air.from_dash_jump;
    ints[7] = fbits(s->dash.t);
    ints[8] = fbits(s->air.wall_fatigue);
    ints[9] = fbits(s->air.air_control_t);
    uint32_t tails[2] = { fbits(s->slide.t), fbits(s->mantle.t) };
    for (int k = 0; k < 10; k++) h = fnv(h, v[k]);
    for (int k = 0; k < 10; k++) h = fnv(h, ints[k]);
    for (int k = 0; k < 2; k++) h = fnv(h, tails[k]);
    printf("%d %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x "
           "%d %d %d %d %d %d %d %d %08x %08x %08x %08x %08x %016llx\n",
           m->tick,
           v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[8], v[9],
           flags, ints[2], ints[3], ints[4], ints[5], ints[6],
           (int)s->dash.active, (int)s->dash.ground, ints[7], ints[8], ints[9],
           tails[0], tails[1], (unsigned long long)h);
  }
  if (hash) {
    printf("# events wallJumps=%d airJumps=%d mantleEntries=%d landings=%d maxHspeed=%.6f maxY=%.6f\n",
           ev_wall, ev_air, ev_mantle, ev_land, max_hs, max_y);
  }
  return h;
}

int main(int argc, char **argv) {
  int preset = 2, runs = 20, ticks = 20000, hash = 0, matched = 0, hz = 0;
  for (int i = 1; i < argc; i++) {
    if (!strcmp(argv[i], "--preset") && i + 1 < argc) preset = atoi(argv[++i]);
    else if (!strcmp(argv[i], "--runs") && i + 1 < argc) runs = atoi(argv[++i]);
    else if (!strcmp(argv[i], "--ticks") && i + 1 < argc) ticks = atoi(argv[++i]);
    else if (!strcmp(argv[i], "--matched") && i + 1 < argc) matched = atoi(argv[++i]);
    else if (!strcmp(argv[i], "--hash")) hash = 1;
    else if (!strcmp(argv[i], "--hz") && i + 1 < argc) hz = atoi(argv[++i]);   // 32, 64 or 128; default tick_dt
    else {
      fprintf(stderr, "usage: %s [--preset 1..4] [--runs N] [--ticks N] [--matched N] [--hash] [--hz 32|64|128]\n", argv[0]);
      return 2;
    }
  }
  if (preset < 1 || preset > SCENE_PRESETS || runs < 1 || ticks < 1 || matched < 0) {
    fprintf(stderr, "sim_bench: bad argument\n");
    return 2;
  }

  InitGame();
  if (hz == 32 || hz == 64 || hz == 128) g.params.tick_dt = 1.0f / (float)hz;
  setup(&g, preset - 1);

  if (hash) {
    reset_state(&g);
    printf("# fields tick feetX feetY feetZ velX velY velZ eyeH yaw pitch stamina flags airJumps "
           "airDashes airWallJumps airDownDashes airFromDashJump dashActive dashGround dashT "
           "wallFatigue airCtrl slideT mantleT hash\n");
    printf("# sim_bench hash preset=%d tris=%d ticks=%d\n", preset, g.world.tri_count, ticks);
    uint64_t h = run_ticks(&g, ticks, 1);
    const Player *pl = &g.player;
    printf("# end hash=%016llx feet=%.9g,%.9g,%.9g vel=%.9g,%.9g,%.9g ticks=%d\n",
           (unsigned long long)h, pl->feet.x, pl->feet.y, pl->feet.z,
           pl->vel.x, pl->vel.y, pl->vel.z, g.move.tick);
    return 0;
  }

  double *us = malloc(sizeof(double) * (size_t)runs);
  if (!us) return 2;
  printf("# sim_bench timing preset=%d tris=%d ticks/run=%d runs=%d matched=%d\n",
         preset, g.world.tri_count, ticks, runs, matched);
  for (int r = 0; r < runs; r++) {
    double total_us = 0.0;
    if (matched > 0) {
      // Restart the script every `matched` ticks so both builds time the same trajectory
      // prefix from the same state, before numerical divergence can send them down
      // different collision paths.
      int done = 0;
      while (done < ticks) {
        int n = ticks - done < matched ? ticks - done : matched;
        reset_state(&g);
        double t0 = now_us();
        run_ticks(&g, n, 0);
        total_us += now_us() - t0;
        done += n;
      }
    } else {
      reset_state(&g);
      double t0 = now_us();
      run_ticks(&g, ticks, 0);
      total_us = now_us() - t0;
    }
    us[r] = total_us / (double)ticks;
    printf("run %d us_per_tick %.6f\n", r + 1, us[r]);
  }
  qsort(us, (size_t)runs, sizeof(double), cmp_double);
  double med = runs & 1 ? us[runs / 2] : 0.5 * (us[runs / 2 - 1] + us[runs / 2]);
  int p90i = (int)((runs * 9 + 9) / 10) - 1;   // nearest rank
  if (p90i < 0) p90i = 0;
  if (p90i >= runs) p90i = runs - 1;
  printf("# median_us_per_tick %.6f\n# p90_us_per_tick %.6f\n", med, us[p90i]);
  free(us);
  return 0;
}
