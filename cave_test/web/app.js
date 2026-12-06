// Wheel and touch go to accumulators the wasm reads once per frame (update.c sample_input).
var cv = document.getElementById("c");
window["__wheel"] = 0; window["__drag"] = 0; window["__touching"] = 0;
var lastY = null;
cv.addEventListener("wheel", function (e) {
  e.preventDefault();
  var k = e.deltaMode === 1 ? 40 : e.deltaMode === 2 ? cv.clientHeight : 1;   // lines, pages -> px
  window["__wheel"] += e.deltaY * k;
}, { passive: false });
cv.addEventListener("touchstart", function (e) {
  e.preventDefault();
  if (e.touches.length === 1) { lastY = e.touches[0].clientY; window["__touching"] = 1; }
}, { passive: false });
cv.addEventListener("touchmove", function (e) {
  e.preventDefault();
  if (lastY !== null && e.touches.length > 0) {
    var y = e.touches[0].clientY;
    window["__drag"] += y - lastY;
    lastY = y;
  }
}, { passive: false });
function touchEnd(e) { if (e.touches.length === 0) { lastY = null; window["__touching"] = 0; } }
cv.addEventListener("touchend", touchEnd);
cv.addEventListener("touchcancel", touchEnd);
window.addEventListener("keydown", function (e) {
  var k = e.code;
  if (k === "Space" || k === "ArrowUp" || k === "ArrowDown" || k === "PageUp" || k === "PageDown" || k === "Home" || k === "End") e.preventDefault();
});
RaylibApp({ canvas: cv }).then(function (M) { window.__M = M; cv.focus(); });
