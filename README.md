# grokbot_play

Monorepo for grokbot.

Each project is a directory at the root.

## Projects

- [`raylib_3D_test`](raylib_3D_test/) — raylib 3D test, packed by Histos into one offline HTML file.
  - `src/` — game source
  - `web/` — page shell packed with the build
  - `verify/` — browser checks
  - `build.sh`, `histos.yaml` — build and pack, at the project root
