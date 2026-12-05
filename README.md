# grokbot_play

Monorepo for grokbot.

Each project is a directory at the root.

## Projects

- [`raylib_3D_test`](raylib_3D_test/) — raylib 3D test, packed by Histos into one offline HTML file.
  - `src/` — game source
  - `web/` — page shell packed with the build
  - `verify/` — browser checks
  - `build.sh`, `histos.yaml` — build and pack, at the project root

## Dev shells

Each project directory has a `devshell.nix` that defines its own dev env. The root flake collects those shells.

- `nix develop` — shared tools for every project. Right now that is Histos.
- `nix develop .#raylib_3D_test` — the shared tools, plus Emscripten and raylib 6.2 for `raylib_3D_test`.
- `nix develop .#three_test` — the shared tools, plus bun for `three_test`. three.js comes from npm through bun, pinned in `three_test/package.json` and `three_test/bun.lock`.

## Publish

The packed HTML is built here, in the project Nix shell, and committed in the project:

```sh
nix develop .#raylib_3D_test --command bash -c 'cd raylib_3D_test && ./build.sh'
```

That writes `raylib_3D_test/raylib_3D_test.html`.

CD does not build. When that committed file lands on `main`, `.github/workflows/publish-pages.yml` copies it to [chetgdp/chetgdp.github.io](https://github.com/chetgdp/chetgdp.github.io) as `raylib_3D_test.html`.

