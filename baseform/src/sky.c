// sky.c
// Day-night cycle: the oh-my-pi splash's time-of-day light set (sky.ts skyAt), evaluated once a
// frame from DEFAULT_SKY into the std140 block every fragment program reads. Only the positions
// changed from the splash: its screen-space sun and moon become directions on one arc.
#include "game.h"
#include <math.h>
#include <stddef.h>

static float sst(float a, float b, float x) {
  float t = (x - a) / (b - a);
  t = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
  return t * t * (3.0f - 2.0f * t);
}

// sky.ts lerpK: the segment whose upper key the elevation has not passed, clamped at both ends.
static Vector3 lerp_k(const SkySpec *k, const Vector3 *c, float e) {
  int i = 0;
  while (i < SKY_KEYS - 2 && e > k->ke[i + 1]) i++;
  float t = (e - k->ke[i]) / (k->ke[i + 1] - k->ke[i]);
  t = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
  return Vector3Lerp(c[i], c[i + 1], t);
}

// sky.ts sunPhase: 0..12 from sunrise to sunset, 12..24 through the night.
static float sun_phase(const SkySpec *k, float h) {
  float dl = k->sunset - k->sunrise;
  if (h >= k->sunrise && h <= k->sunset) return (h - k->sunrise) * (12.0f / dl);
  return 12.0f + fmodf(fmodf(h - k->sunset, 24.0f) + 24.0f, 24.0f) * (12.0f / (24.0f - dl));
}

static void put3(float *o, Vector3 v) { o[0] = v.x; o[1] = v.y; o[2] = v.z; }
static void put4(float *o, Vector4 v) { o[0] = v.x; o[1] = v.y; o[2] = v.z; o[3] = v.w; }

// The arc: phase angle a runs 0 at sunrise to pi at sunset. Rise and set sit opposite on the
// horizon; the arc's plane leans arc_tilt_deg toward cross(rise, up), so noon is 90 - tilt high.
// The moon is the same arc 12 h on, which is the opposite direction (the splash's pos(h + 12)).
static Vector3 arc_dir(const SkySpec *k, float a) {
  Vector3 set = Vector3Normalize(k->set_dir), rise = Vector3Negate(set), up = { 0.0f, 1.0f, 0.0f };
  Vector3 lean = Vector3CrossProduct(rise, up);
  float t = k->arc_tilt_deg * (PI / 180.0f);
  Vector3 top = Vector3Add(Vector3Scale(up, cosf(t)), Vector3Scale(lean, sinf(t)));
  return Vector3Normalize(Vector3Add(Vector3Scale(rise, cosf(a)), Vector3Scale(top, sinf(a))));
}

void sky_compute(const SkySpec *k, float h, float time, SkyBlock *b, float *el_out) {
  float ph = sun_phase(k, h);
  float el = sinf(PI * ph / 12.0f), mel = sinf(PI * (ph - 12.0f) / 12.0f);
  Vector3 sun = arc_dir(k, PI * ph / 12.0f), moon = Vector3Negate(sun);
  float day = sst(k->day_sst.x, k->day_sst.y, el);
  float warm = sst(k->warm_sst.x, k->warm_sst.y, el) * (1.0f - sst(k->warm_sst.z, k->warm_sst.w, el));
  float mo = sst(k->moon_sst.x, k->moon_sst.y, mel) * (1.0f - sst(k->moon_sst.z, k->moon_sst.w, el)) * k->moon_peak;
  Vector3 sc = lerp_k(k, k->ks, el);
  // The key light switches source where the splash does; both are near zero there.
  if (day > k->day_sst.z) {
    put3(b->key_dir, sun);
    put3(b->key, Vector3Scale(sc, k->sun_key_scale * day * k->sun_gain));
  } else {
    put3(b->key_dir, moon);
    put3(b->key, Vector3Scale(k->moon_key, mo * k->moon_gain));
  }
  put3(b->sun_dir, sun);
  put3(b->moon_dir, moon);
  b->sun_vis = sst(k->sun_vis_sst.x, k->sun_vis_sst.y, el);
  b->moon_vis = mo;
  b->warm = warm;
  b->stars = 1.0f - sst(k->star_sst.x, k->star_sst.y, el);
  put3(b->zc, lerp_k(k, k->kz, el));
  put3(b->hc, lerp_k(k, k->kh, el));
  put3(b->sc, sc);
  const float *m = k->mist_h;
  b->mist = sst(m[0], m[1], h) * (1.0f - sst(m[2], m[3], h)) +
            k->mist_dusk * sst(m[4], m[5], h) * (1.0f - sst(m[6], m[7], h));
  b->sun_mid = sst(k->mid_sst.x, k->mid_sst.y, el) * sst(k->mid_sst.z, k->mid_sst.w, el);
  b->time = time;
  put4(b->sun_disc, k->sun_disc);
  put4(b->sun_amp, k->sun_amp);
  put4(b->moon_disc, k->moon_disc);
  put4(b->moon_amp, k->moon_amp);
  put3(b->moon_col, k->moon_col);
  b->moon_col[3] = k->grad_pow;
  put4(b->band, k->band);
  put4(b->haze, k->haze);
  put4(b->star, k->stars);
  put4(b->star_shape, k->star_shape);
  put3(b->star_col, k->star_col);
  b->star_col[3] = k->star_fade.x;
  b->star_shape[3] = k->star_fade.y;
  if (el_out) *el_out = el;
}

// Advance the hour (scrub > pause > run) and refill the block. dir is -1, 0 or 1 from the scrub keys.
void sky_frame(Scene *s, float dt, int dir) {
  const SkySpec *k = &DEFAULT_SKY;
  Sky *y = &s->sky;
  y->scrubbing = dir != 0;
  if (dir) y->hour += (float)dir * k->scrub_hours_s * dt;
  else if (!y->paused) y->hour += 24.0f * dt / k->cycle_s;
  y->hour = fmodf(fmodf(y->hour, 24.0f) + 24.0f, 24.0f);
  y->time += dt;
  sky_compute(k, y->hour, y->time, &y->block, &y->el);
  // The brightness step lands in the block itself, so every lighting path that reads the key
  // radiance sees it, and so does the per-vertex sweep's check for a changed key (vgi.c).
  if (y->block.key_dir[0] == y->block.sun_dir[0] && y->block.key_dir[1] == y->block.sun_dir[1] &&
      y->block.key_dir[2] == y->block.sun_dir[2])
    for (int i = 0; i < 3; i++) y->block.key[i] *= DEFAULT_SUN_BRIGHT[y->sun_step];
}

// The vertical arena's lights follow the cycle: off while the sun is above lamp_el_on, fully on
// below lamp_el_full, and a smoothstep between, so dusk fades them in and dawn fades them out. Every
// other scene keeps the L toggle alone. L in the arena overrides: forced on, forced off, then back
// to the cycle.
float lights_level(const Scene *s) {
  if (s->spec.layout != SCENE_VERTICAL) return s->light.lights ? 1.0f : 0.0f;
  if (s->light.lamp_override == 1) return 1.0f;
  if (s->light.lamp_override == 2) return 0.0f;
  const VerticalSpec *v = &DEFAULT_VERTICAL;
  return 1.0f - sst(v->lamp_el_full, v->lamp_el_on, s->sky.el);
}

int lights_on(const Scene *s) { return lights_level(s) > 0.0f; }

// common.fs reads the block by std140 offsets; the C mirror has to land on the same bytes.
_Static_assert(sizeof(SkyBlock) == 272, "SkyBlock must match the std140 Sky block in common.fs");
_Static_assert(offsetof(SkyBlock, sun_disc) == 112 && offsetof(SkyBlock, star_col) == 256,
               "SkyBlock offsets must match the std140 Sky block in common.fs");
