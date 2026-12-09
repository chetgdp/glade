# Glade

Monorepo for graphics experimentation. Working on developing a style:

>Ray and path tracing in WebGL2. The meshes have PS2 or lower level of polygon fidelity, and the polycount is what the test measures, not a PS2 art style. The lighting is high quality. Surfaces use PBR, because it is the best way to make surfaces interact with light. The style has no textures, or very few, because textures are a large part of a game's payload size. Procedural textures are computed on the fly with math in place of texture data.

Each project is a directory at the root.

## Projects

- [`raylib_3D_test`](raylib_3D_test/) — raylib 3D test with ray-traced lighting (sun shadow ray plus a 64-ray bounce, traced per pixel in GLSL ES 3.00 on WebGL2), packed by Histos into one offline HTML file.
  - `src/` — game source; `perf.c` frame-time, 1% low and GPU-time HUD
  - `src/shaders/` — `lit.fs` ray tracing, `blur.fs` edge-aware blur of the half-resolution bounce
  - Keys: B bounce on/off, H half-resolution bounce on/off, N blur on/off
  - `web/` — page shell packed with the build
  - `build.sh`, `histos.yaml` — build and pack, at the project root
- [`three_test`](three_test/) — three.js spinning cube, bundled and minified by bun, packed by Histos into one offline HTML file.
- [`bevy_test`](bevy_test/) — Bevy spinning cube, compiled to WASM with wasm-bindgen, packed by Histos into one offline HTML file.
  - `src/` — `main.rs` wiring; `default.rs` tunables; `game.rs` components/resources; `init.rs`, `update.rs` (FixedUpdate 64 Hz), `draw.rs`
- [`cave_test`](cave_test/) — Plato's cave, seen as the prisoner: you sit facing a rough rock wall, the fire and the carried letters are behind you, and the article is the letters' flickering shadow on the rock. Scroll to read. raylib + C on WebGL2, packed by Histos into one offline HTML file.
  - `article.txt` — the words on the wall: Republic VII 514a–517c, Jowett's translation (public domain, Project Gutenberg #1497). `# ` title, `## ` subtitle, blank line between paragraphs. Swap the file for other words.
  - `src/` — `scene.h` structs; `default.h` tunables; `game.h` the one `Scene g`; `init.c` fonts, line wrap, fit to screen; `update.c` 64 Hz scroll, flicker, camera sway; `draw.c` per-frame letter mask and the scene; `main.c` loop
  - `src/shaders/` — GLSL ES 3.00, compiled in with `#embed`
- [`raytrace_ps2_test`](raytrace_ps2_test/) — PS2-scale low-poly meshes lit by per-pixel ray tracing in GLSL ES 3.00 on WebGL2. Spec: `docs/ps2_raytracing_test_specification.md`. Step 2: a procedural town (~120k triangles, flat colours) rasterised with sun and sky shading, no rays yet.
  - `src/generate.c` builds the town at startup from `SceneSpec` in `default.h`; collision is a separate list of boxes

## Dev shells

Each project directory has a `devshell.nix` that defines its own dev env. The root flake collects those shells.

- `nix develop` — shared tools for every project. Right now that is Histos.
- `nix develop .#raylib_3D_test` — the shared tools, plus Emscripten and raylib 6.2 for `raylib_3D_test`.
- `nix develop .#three_test` — the shared tools, plus bun for `three_test`. three.js comes from npm through bun, pinned in `three_test/package.json` and `three_test/bun.lock`.
- `nix develop .#cave_test` — the shared tools, plus Emscripten, raylib 6.2, ET Book (title bold, body roman; nixpkgs#et-book) for `cave_test`.
- `nix develop .#raytrace_ps2_test` — the shared tools, plus Emscripten and raylib 6.2 for `raytrace_ps2_test`.
- `nix develop .#bevy_test` — the shared tools, plus rustc/cargo (nixpkgs rustc ships the wasm32 std), wasm-bindgen-cli 0.2.130 and binaryen for `bevy_test`. Bevy comes from crates.io, pinned in `bevy_test/Cargo.toml` and `bevy_test/Cargo.lock`.

## Publish

The packed HTML is built here, in the project Nix shell, and committed in the project:

```sh
nix develop .#raylib_3D_test --command bash -c 'cd raylib_3D_test && ./build.sh'
```

That writes `raylib_3D_test/raylib_3D_test.html`. The others build the same way:

```sh
nix develop .#three_test --command bash -c 'cd three_test && ./build.sh'
nix develop .#bevy_test --command bash -c 'cd bevy_test && ./build.sh'
nix develop .#cave_test --command bash -c 'cd cave_test && ./build.sh'
```

CD does not build. When that committed file lands on `main`, `.github/workflows/publish-pages.yml` copies it to [chetgdp/chetgdp.github.io](https://github.com/chetgdp/chetgdp.github.io) as `raylib_3D_test.html`. `publish-pages-three_test.yml`, `publish-pages-bevy_test.yml` and `publish-pages-cave_test.yml` do the same for `three_test.html`, `bevy_test.html` and `cave_test.html`.

Live: <https://chetgdp.github.io/raylib_3D_test>, <https://chetgdp.github.io/three_test>, <https://chetgdp.github.io/bevy_test>, <https://chetgdp.github.io/cave_test>

