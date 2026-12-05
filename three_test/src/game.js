// game.js
// THE piece of data we are operating on. Everything the program knows lives in `g`.
// Plain numbers and arrays are the sim; `gpu` holds the three.js objects the draw reads.
import { DEFAULT_PARAMS } from "./default.js";

export const g = {
  params: DEFAULT_PARAMS,
  input: { dt: 0, width: 0, height: 0, pixel_ratio: 1 },   // sampled each frame
  sim: {
    accum: 0,               // frame time not yet simulated
    tick: 0,                // fixed-step counter
    cube: { rot: { x: 0, y: 0 }, prev: { x: 0, y: 0 } },   // radians; prev is last tick, for render interpolation
  },
  gpu: { renderer: null, scene: null, camera: null, cube: null },   // filled by init
  frames: 0,
};
