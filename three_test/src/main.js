// main.js
// the loop: sample input -> fixed ticks -> draw.
import { g } from "./game.js";
import { init } from "./init.js";
import { sample_input, run_ticks } from "./update.js";
import { draw } from "./draw.js";

let last_ms = performance.now();

function frame(now_ms) {
  sample_input(g, now_ms, last_ms);
  last_ms = now_ms;
  const alpha = run_ticks(g);
  draw(g, alpha);
  requestAnimationFrame(frame);
}

init(g, document.getElementById("c"));
requestAnimationFrame(frame);
