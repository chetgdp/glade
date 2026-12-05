// default.js
// all tunable parameters. One place, no magic numbers in update.js or draw.js.
export const DEFAULT_PARAMS = {
  tick_dt: 1 / 64,          // fixed simulation step, seconds (same 64 Hz as raylib_3D_test)
  max_ticks_per_frame: 8,   // bound on catch-up work after a stall
  spin_rate: { x: 0.6, y: 1.0 },   // rad/s
  fov_deg: 60,
  near: 0.1,
  far: 100,
  max_pixel_ratio: 2,
};
