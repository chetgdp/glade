"""Record baseform in headless Chromium on the GPU, for viewing on a phone.

Usage: record_gameplay.py [url] [out.mp4]
Aborts when WebGL falls back to a software renderer, so a recording never
shows CPU-rendered frame rates.
"""
import shutil, subprocess, sys, tempfile, time
from pathlib import Path
from playwright.sync_api import sync_playwright

url = sys.argv[1] if len(sys.argv) > 1 else "http://127.0.0.1:8095/baseform.html?spawn=1&hud=0"
out = Path(sys.argv[2] if len(sys.argv) > 2 else "recordings/zombie.mp4")
out.parent.mkdir(parents=True, exist_ok=True)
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
        page.wait_for_timeout(10000)
        video = page.video.path()
        ctx.close()
    finally:
        browser.close()

subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-i", video, "-c:v", "libx264",
                "-pix_fmt", "yuv420p", "-movflags", "+faststart", str(out)], check=True)
shutil.rmtree(tmp)
print(out, out.stat().st_size)
