// update.js
// input -> sim. sample_input writes g.input; tick advances g.sim by one fixed step.
// Neither touches g.gpu.

export function sample_input(g, now_ms, last_ms) {
  const i = g.input;
  i.dt = Math.min((now_ms - last_ms) / 1000, 0.1);   // clamp so a background tab can't dump a huge step
  i.width = window.innerWidth;
  i.height = window.innerHeight;
  i.pixel_ratio = Math.min(window.devicePixelRatio || 1, g.params.max_pixel_ratio);
}

export function tick(g) {
  const c = g.sim.cube, p = g.params;
  c.prev.x = c.rot.x;
  c.prev.y = c.rot.y;
  c.rot.x += p.spin_rate.x * p.tick_dt;
  c.rot.y += p.spin_rate.y * p.tick_dt;
  g.sim.tick++;
}

// Run as many fixed ticks as the frame time owes. Returns the interpolation fraction 0..1.
export function run_ticks(g) {
  const s = g.sim, dt = g.params.tick_dt;
  s.accum += g.input.dt;
  let n = 0;
  while (s.accum >= dt && n < g.params.max_ticks_per_frame) {
    tick(g);
    s.accum -= dt;
    n++;
  }
  if (n === g.params.max_ticks_per_frame) s.accum = 0;
  return s.accum / dt;
}
