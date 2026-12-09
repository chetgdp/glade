// perf.c
// frame profiling: wall-clock frame times, GPU time from WebGL timer queries, and the HUD readout.
#include "game.h"
#include <stdlib.h>
#include <string.h>

// GPU time per frame via EXT_disjoint_timer_query_webgl2, or EXT_disjoint_timer_query where
// Firefox exposes only the WebGL1 name on WebGL2 contexts. Both use the WebGL2 query API with
// the same enums. Queries resolve a few frames late, so a small FIFO of them is kept in flight.
// Numeric GL enums instead of extension fields, because --closure 1 may rename property names
// it has no externs for.
//   0x88BF TIME_ELAPSED_EXT, 0x8FBB GPU_DISJOINT_EXT, 0x8867 QUERY_RESULT_AVAILABLE, 0x8866 QUERY_RESULT
EM_JS(int, gpu_timer_init, (void), {
  var ext = GLctx.getExtension("EXT_disjoint_timer_query_webgl2")
         || GLctx.getExtension("EXT_disjoint_timer_query");
  globalThis["__gpuTimer"] = ext ? { pending: [], spare: [] } : null;
  return ext ? 1 : 0;
});
EM_JS(void, gpu_timer_begin, (void), {
  var t = globalThis["__gpuTimer"];
  if (!t || t.pending.length >= 8) return;
  var q = t.spare.pop() || GLctx.createQuery();
  GLctx.beginQuery(0x88BF, q);
  t.active = q;
});
EM_JS(void, gpu_timer_end, (void), {
  var t = globalThis["__gpuTimer"];
  if (!t || !t.active) return;
  GLctx.endQuery(0x88BF);
  t.pending.push(t.active);
  t.active = null;
});
// Newest resolved GPU time in ms, or -1 when none resolved this frame.
EM_JS(float, gpu_timer_poll, (void), {
  var t = globalThis["__gpuTimer"];
  if (!t) return -1;
  var ms = -1;
  var disjoint = GLctx.getParameter(0x8FBB);
  while (t.pending.length && GLctx.getQueryParameter(t.pending[0], 0x8867)) {
    var q = t.pending.shift();
    if (!disjoint) ms = GLctx.getQueryParameter(q, 0x8866) / 1e6;
    t.spare.push(q);
  }
  return ms;
});
// Measurement only: frame time under vsync is the display interval, not the frame's cost.
EM_JS(int, page_flag_novsync, (void), {
  return new URLSearchParams(location.search).has("novsync") ? 1 : 0;
});
// Measurement only (temporary): one entry per frame so a WebDriver script can average GPU time
// over an exact wall-clock window instead of reading the HUD at one instant.
EM_JS(void, perf_log_frame, (float g, float ft), {
  var L = globalThis["__frameLog"] || (globalThis["__frameLog"] = []);
  L.push([performance.now(), g, ft]);
  if (L.length > 6000) L.splice(0, L.length - 6000);
});
EM_JS(void, perf_publish, (float g, float a, float f, float w), {
  globalThis["__perf"] = { gpu: g, avg: a, fps: f, worst: w };
});

void perf_init(Perf *p) {
  p->gpu_ok = gpu_timer_init();
  p->vsync_off = page_flag_novsync();
}

static int cmp_float(const void *a, const void *b) {
  float x = *(const float *)a, y = *(const float *)b;
  return (x > y) - (x < y);
}

// Recompute the readout from the ring. Runs a few times a second so the numbers stay legible.
static void perf_summarize(Perf *p) {
  int n = p->count;
  if (n == 0) return;
  float sum = 0.0f, worst = 0.0f, win = 0.0f;
  int in_win = 0;
  // FPS is frames drawn in the last second of wall-clock time, newest first.
  for (int i = 1; i <= n; i++) {
    float ms = p->ms[(p->next - i + PERF_FRAMES) % PERF_FRAMES];
    if (win >= 1000.0f) break;
    win += ms; in_win++;
    sum += ms;
    if (ms > worst) worst = ms;
  }
  p->fps = in_win * 1000.0f / win;
  p->avg_ms = sum / in_win;
  p->worst_ms = worst;
  // 1% low: the frame rate of the slowest 1% of frames over the whole ring.
  static float sorted[PERF_FRAMES];
  memcpy(sorted, p->ms, sizeof(float) * n);
  qsort(sorted, n, sizeof(float), cmp_float);
  p->low1_fps = 1000.0f / sorted[(int)(n * 0.99f) < n ? (int)(n * 0.99f) : n - 1];
  float gsum = 0.0f;
  int gn = 0;
  for (int i = 1; i <= n && i <= in_win; i++) {
    float g = p->gpu[(p->next - i + PERF_FRAMES) % PERF_FRAMES];
    if (g >= 0.0f) { gsum += g; gn++; }
  }
  p->gpu_avg_ms = gn ? gsum / gn : -1.0f;
  perf_publish(p->gpu_avg_ms, p->avg_ms, p->fps, p->worst_ms);
}

// GetFrameTime on the web is the interval between animation frames, so it includes the
// browser's vsync wait: it is what the player sees, not what the frame costs.
void perf_frame(Perf *p) {
  float g = gpu_timer_poll();
  p->ms[p->next] = GetFrameTime() * 1000.0f;
  p->gpu[p->next] = g;
  perf_log_frame(g, p->ms[p->next]);
  p->next = (p->next + 1) % PERF_FRAMES;
  if (p->count < PERF_FRAMES) p->count++;
  double now = GetTime();
  if (now - p->shown_at >= 0.25) { perf_summarize(p); p->shown_at = now; }
}

void perf_begin_gpu(void) { gpu_timer_begin(); }
void perf_end_gpu(void) { gpu_timer_end(); }

// Graph full height is 16.7 ms (60 fps); lines at 8.3 ms (120 fps) and 4.2 ms (240 fps).
void perf_draw(const Perf *p) {
  const Color txt = { 255, 255, 255, 235 };
  DrawText(TextFormat("%.1f FPS   avg %.2f ms   worst %.2f ms   1%% low %.0f FPS%s",
                      p->fps, p->avg_ms, p->worst_ms, p->low1_fps,
                      p->vsync_off ? "   vsync off" : ""), 10, 10, 20, txt);
  if (!p->gpu_ok) DrawText("GPU n/a (no EXT_disjoint_timer_query)", 10, 34, 20, txt);
  else if (p->gpu_avg_ms < 0.0f) DrawText("GPU waiting for query results", 10, 34, 20, txt);
  else DrawText(TextFormat("GPU %.2f ms", p->gpu_avg_ms), 10, 34, 20, (Color){ 120, 220, 255, 235 });

  const int shown = 240, bw = 2, gx = 10, gy = 60, gw = shown * bw, gh = 100;
  const float full = 1000.0f / 60.0f;
  DrawRectangle(gx, gy, gw, gh, (Color){ 0, 0, 0, 120 });
  int n = p->count < shown ? p->count : shown;
  for (int i = 0; i < n; i++) {
    int slot = (p->next - n + i + PERF_FRAMES) % PERF_FRAMES;
    float ms = p->ms[slot];
    int bh = (int)fminf(ms / full * gh, (float)gh);
    Color c = ms <= 4.6f ? (Color){ 110, 220, 120, 230 }
            : ms <= 8.8f ? (Color){ 200, 220, 90, 230 }
            : ms <= 17.0f ? (Color){ 240, 170, 60, 230 } : (Color){ 235, 70, 60, 230 };
    int x = gx + (shown - n + i) * bw;
    DrawRectangle(x, gy + gh - bh, bw, bh, c);
    float g = p->gpu[slot];
    if (g >= 0.0f) {
      int gyh = (int)fminf(g / full * gh, (float)gh);
      DrawRectangle(x, gy + gh - gyh, bw, 2, (Color){ 120, 220, 255, 255 });
    }
  }
  const float marks[2] = { 1000.0f / 120.0f, 1000.0f / 240.0f };
  const char *labels[2] = { "120", "240" };
  for (int i = 0; i < 2; i++) {
    int y = gy + gh - (int)(marks[i] / full * gh);
    DrawRectangle(gx, y, gw, 1, (Color){ 255, 255, 255, 110 });
    DrawText(labels[i], gx + gw + 4, y - 5, 10, txt);
  }
  DrawText("60", gx + gw + 4, gy - 5, 10, txt);
}
