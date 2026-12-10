// Wheel and touch go to accumulators the wasm reads once per frame (update.c sample_input).
var cv = document.getElementById("c");
window["__wheel"] = 0; window["__drag"] = 0; window["__touching"] = 0;
// The walking view's mouse look: movementX/Y while the pointer is locked, read once per frame (update.c).
window["__lookX"] = 0; window["__lookY"] = 0; window["__wantLock"] = 0;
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
// The walking keys (copied from raylib_3D_test): keep the browser from scrolling, searching or
// zooming on them while the canvas has focus. Enter (re-shackle) too.
function blockKeys(e) {
  var k = e.code;
  if (k === "Space" || k === "ShiftLeft" || k === "ShiftRight" ||
      k === "ControlLeft" || k === "ControlRight" ||
      k === "KeyW" || k === "KeyA" || k === "KeyS" || k === "KeyD" || k === "Enter") {
    e.preventDefault();
  }
}
cv.addEventListener("keydown", blockKeys);
cv.addEventListener("keyup", blockKeys);
// Ctrl is crouch, so Ctrl+W is easy to hit while moving. Browsers do not let a page cancel
// Ctrl+W, so ask before leaving while Ctrl is held on the canvas.
var ctrlHeld = false;
window.addEventListener("keydown", function (e) { if (e.code === "ControlLeft" || e.code === "ControlRight") ctrlHeld = true; });
window.addEventListener("keyup", function (e) { if (e.code === "ControlLeft" || e.code === "ControlRight") ctrlHeld = false; });
window.addEventListener("blur", function () { ctrlHeld = false; });
window.addEventListener("beforeunload", function (e) {
  if (ctrlHeld && document.activeElement === cv) { e.preventDefault(); e.returnValue = ""; }
});
document.addEventListener("mousemove", function (e) {
  if (document.pointerLockElement === cv) {
    window["__lookX"] += e.movementX;
    window["__lookY"] += e.movementY;
  }
});
// Click captures the pointer, but only once the chains are off (the C side sets __wantLock):
// chained, the cursor still sways the view and the wheel still reads on. Esc releases the lock.
cv.addEventListener("click", function () {
  cv.focus();
  if (window["__wantLock"] && document.pointerLockElement !== cv && cv.requestPointerLock) {
    var p = cv.requestPointerLock();
    if (p && p.catch) p.catch(function () {});
  }
});
RaylibApp({ canvas: cv }).then(function () { cv.focus(); });
