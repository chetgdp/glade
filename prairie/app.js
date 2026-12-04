var cv = document.getElementById("c");
window["__lookX"]=0; window["__lookY"]=0;
function blockKeys(e) {
  var k = e.code;
  if (k === "Space" || k === "ShiftLeft" || k === "ShiftRight" ||
      k === "ControlLeft" || k === "ControlRight" ||
      k === "KeyW" || k === "KeyA" || k === "KeyS" || k === "KeyD" || k === "KeyF") {
    e.preventDefault();
  }
}
cv.addEventListener("keydown", blockKeys);
cv.addEventListener("keyup", blockKeys);
window.addEventListener("keydown", function (e) { if (document.activeElement === cv) blockKeys(e); });
window.addEventListener("keyup", function (e) { if (document.activeElement === cv) blockKeys(e); });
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
cv.addEventListener("click", function () {
  cv.focus();
  if (document.pointerLockElement !== cv && cv.requestPointerLock) {
    var p = cv.requestPointerLock();
    if (p && p.catch) p.catch(function () {});
  }
});
RaylibApp({ canvas: cv }).then(function (M) {
  window.__M = M;
  cv.focus();
});
