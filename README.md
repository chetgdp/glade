# grokbot_play

Monorepo for grokbot.

Each project is a directory at the root.

## Projects

- [`raylib_3D_test`](raylib_3D_test/) — raylib 3D test, packed by Histos into one offline HTML file.
  - `src/` — game source
  - `web/` — page shell packed with the build
  - `verify/` — browser checks
  - `build.sh`, `histos.yaml` — build and pack, at the project root
- [`three_test`](three_test/) — three.js spinning cube, bundled and minified by bun, packed by Histos into one offline HTML file.
- [`bevy_test`](bevy_test/) — Bevy spinning cube, compiled to WASM with wasm-bindgen, packed by Histos into one offline HTML file.
  - `src/` — `main.rs` wiring; `default.rs` tunables; `game.rs` components/resources; `init.rs`, `update.rs` (FixedUpdate 64 Hz), `draw.rs`
  - `verify/` — headless Chrome check

## Dev shells

Each project directory has a `devshell.nix` that defines its own dev env. The root flake collects those shells.

- `nix develop` — shared tools for every project. Right now that is Histos.
- `nix develop .#raylib_3D_test` — the shared tools, plus Emscripten and raylib 6.2 for `raylib_3D_test`.
- `nix develop .#three_test` — the shared tools, plus bun for `three_test`. three.js comes from npm through bun, pinned in `three_test/package.json` and `three_test/bun.lock`.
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
```

CD does not build. When that committed file lands on `main`, `.github/workflows/publish-pages.yml` copies it to [chetgdp/chetgdp.github.io](https://github.com/chetgdp/chetgdp.github.io) as `raylib_3D_test.html`. `publish-pages-three_test.yml` and `publish-pages-bevy_test.yml` do the same for `three_test.html` and `bevy_test.html`.

Live: <https://chetgdp.github.io/raylib_3D_test>, <https://chetgdp.github.io/three_test>, <https://chetgdp.github.io/bevy_test>

