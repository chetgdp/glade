// noise.c
// blue noise rank maps by void-and-cluster (Ulichney 1993), built at startup: no asset file.
#include "game.h"
#include <stdint.h>
#include <string.h>

#define N BLUE_NOISE_SIZE
#define NN (N * N)

static float lut[NN];      // toroidal Gaussian weight by offset
static float energy[NN];
static uint8_t on[NN];
static int rank_of[NN];

static void splat(int p, float sign) {
  int px = p % N, py = p / N;
  for (int y = 0; y < N; y++) {
    int dy = (y - py + N) % N;
    for (int x = 0; x < N; x++) energy[y * N + x] += sign * lut[dy * N + (x - px + N) % N];
  }
}

// Tightest cluster: the set point with the most energy. Largest void: the empty one with the least.
static int extreme(int want_on) {
  int best = -1;
  for (int i = 0; i < NN; i++) {
    if (on[i] != want_on) continue;
    if (best < 0 || (want_on ? energy[i] > energy[best] : energy[i] < energy[best])) best = i;
  }
  return best;
}

static void rebuild_energy(void) {
  memset(energy, 0, sizeof(energy));
  for (int i = 0; i < NN; i++) if (on[i]) splat(i, 1.0f);
}

// One void-and-cluster map. seed picks the initial pattern, so two calls with different seeds
// give two independent maps with the same spectrum.
static void vac_ranks(uint32_t seed) {
  const float sigma = 1.5f;   // Ulichney's value; smaller gives white-looking noise, larger gives a grid
  for (int y = 0; y < N; y++)
    for (int x = 0; x < N; x++) {
      int dx = x < N / 2 ? x : N - x, dy = y < N / 2 ? y : N - y;
      lut[y * N + x] = expf(-(float)(dx * dx + dy * dy) / (2.0f * sigma * sigma));
    }

  // Initial pattern: a tenth of the cells, from a fixed xorshift seed, then relaxed until the
  // tightest cluster is also the largest void.
  uint32_t r = seed;
  int ones = NN / 10;
  memset(on, 0, sizeof(on));
  for (int placed = 0; placed < ones;) {
    r ^= r << 13; r ^= r >> 17; r ^= r << 5;
    int i = (int)(r % NN);
    if (!on[i]) { on[i] = 1; placed++; }
  }
  rebuild_energy();
  for (;;) {
    int c = extreme(1);
    on[c] = 0; splat(c, -1.0f);
    int v = extreme(0);
    on[v] = 1; splat(v, 1.0f);
    if (v == c) break;
  }
  uint8_t initial[NN];
  memcpy(initial, on, sizeof(on));

  // Ranks below the initial count: strip clusters one by one.
  for (int k = ones - 1; k >= 0; k--) {
    int c = extreme(1);
    on[c] = 0; splat(c, -1.0f);
    rank_of[c] = k;
  }
  // Ranks from the initial count up: fill voids one by one.
  memcpy(on, initial, sizeof(on));
  rebuild_energy();
  for (int k = ones; k < NN; k++) {
    int v = extreme(0);
    on[v] = 1; splat(v, 1.0f);
    rank_of[v] = k;
  }
}

// out8: the legacy BLUE_NOISE_SIZE^2 byte map, ranks scaled 0-255 (mode 1 must not move).
// out_rgba: two 16-bit rank maps packed low byte / high byte, for the 2D jitter of the new mode.
void blue_noise_build(unsigned char *out8, unsigned char *out_rgba) {
  vac_ranks(0x9E3779B9u);
  for (int i = 0; i < NN; i++) {
    out8[i] = (unsigned char)(rank_of[i] * 256 / NN);
    if (!out_rgba) continue;
    out_rgba[4 * i + 0] = (unsigned char)(rank_of[i] & 255);
    out_rgba[4 * i + 1] = (unsigned char)(rank_of[i] >> 8);
  }
  if (!out_rgba) return;
  // A different initial pattern makes the second map independent of the first, so the two
  // per-pixel jitter axes are not a single shifted pattern.
  vac_ranks(0x2545F491u);
  for (int i = 0; i < NN; i++) {
    out_rgba[4 * i + 2] = (unsigned char)(rank_of[i] & 255);
    out_rgba[4 * i + 3] = (unsigned char)(rank_of[i] >> 8);
  }
}
