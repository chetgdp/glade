"""Record baseform in headless Chromium on the GPU, for viewing on a phone.

Usage: record_gameplay.py [url] [out.mp4] [key script]
Key script, space separated: +k key down, -k key up, k press, N wait N ms, shot:PATH screenshot.
MouseLeft and MouseRight are keys too. The game reads them under pointer lock, which headless
Chromium does not grant: a script that uses them makes the page report the canvas as locked.
look:DX,DY turns the view by that many mouse counts, added to the page's window.__lookX/Y over 0.16 s
(headless mouse moves carry no movementX/Y).
With a script the video starts where the script does; without one it runs 10 s.
Aborts when WebGL falls back to a software renderer, so a recording never
shows CPU-rendered frame rates.
"""
import shutil, subprocess, sys, tempfile, time
from pathlib import Path
from playwright.sync_api import sync_playwright

url = sys.argv[1] if len(sys.argv) > 1 else "http://127.0.0.1:8095/baseform.html?spawn=1&hud=0"
out = Path(sys.argv[2] if len(sys.argv) > 2 else "recordings/zombie.mp4")
out.parent.mkdir(parents=True, exist_ok=True)
script = sys.argv[3] if len(sys.argv) > 3 else ""
trim = 0.0
tmp = Path(tempfile.mkdtemp())

with sync_playwright() as p:
    # Headless Chromium uses SwiftShader unless ANGLE is pointed at Metal.
    browser = p.chromium.launch(
        headless=True,
        args=["--use-angle=metal", "--enable-gpu", "--ignore-gpu-blocklist",
              "--enable-unsafe-swiftshader=false"],
        timeout=60_000,
    )
    try:
        ctx = browser.new_context(viewport={"width": 960, "height": 540},
                                  record_video_dir=str(tmp),
                                  record_video_size={"width": 960, "height": 540})
        page = ctx.new_page()
        t0 = time.time()
        page.goto(url, timeout=60_000)
        renderer = page.evaluate("""() => {
            const gl = document.createElement('canvas').getContext('webgl2');
            const e = gl && gl.getExtension('WEBGL_debug_renderer_info');
            return e ? gl.getParameter(e.UNMASKED_RENDERER_WEBGL) : 'none';
        }""")
        print("renderer:", renderer)
        if "swiftshader" in renderer.lower() or renderer == "none":
            sys.exit("software renderer, aborting")
        page.wait_for_selector("canvas", timeout=60_000)
        page.wait_for_timeout(3000)  # wasm start; the build exposes no ready hook
        page.focus("canvas")
        if script:
            trim = time.time() - t0 - 0.3
            if "Mouse" in script:
                page.mouse.move(480, 270)
                page.evaluate("Object.defineProperty(document, 'pointerLockElement', { get: () => document.getElementById('c') })")
            for k in script.split():
                if k.startswith("shot:"): page.screenshot(path=k[5:])
                elif k.lstrip("+-") in ("MouseLeft", "MouseRight"):
                    b = k.lstrip("+-")[5:].lower()
                    if k[0] == "+": page.mouse.down(button=b)
                    elif k[0] == "-": page.mouse.up(button=b)
                    else: page.mouse.down(button=b); page.wait_for_timeout(30); page.mouse.up(button=b)
                elif k.startswith("look:"):
                    dx, dy = (float(v) / 8 for v in k[5:].split(","))
                    for _ in range(8):
                        page.evaluate(f"window.__lookX += {dx}; window.__lookY += {dy}")
                        page.wait_for_timeout(20)
                elif k.startswith("+"): page.keyboard.down(k[1:])
                elif k.startswith("-"): page.keyboard.up(k[1:])
                elif k.isdigit(): page.wait_for_timeout(int(k))
                else: page.keyboard.press(k)
        else:
            page.wait_for_timeout(10000)
        video = page.video.path()
        ctx.close()
    finally:
        browser.close()

subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-ss", f"{trim:.2f}", "-i", video, "-c:v", "libx264",
                "-pix_fmt", "yuv420p", "-movflags", "+faststart", str(out)], check=True)
shutil.rmtree(tmp)
print(out, out.stat().st_size)
