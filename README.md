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

Nix dev shells are scoped.

- `nix develop` — shared tools for every project. Right now that is Histos.
- `nix develop .#raylib_3D_test` — the shared tools, plus Emscripten and raylib 6.2 for `raylib_3D_test`.

## Publish

A push to `main` builds `raylib_3D_test` in its Nix dev shell and publishes the packed HTML to the GitHub Pages repo as `raylib_3D_test.html`.

The workflow is `.github/workflows/publish-pages.yml`. It needs a repository secret `PAGES_TOKEN` that can write Contents on `chetgdp/chetgdp.github.io`.

