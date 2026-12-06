# Dev environment for cave_test.
# Enter with: nix develop .#cave_test
# Same raylib 6.2 + Emscripten as raylib_3D_test, plus the Cinzel font (OFL) whose
# Black weight is baked into the wasm with #embed and cut into the letter mask at startup.
{ pkgs, histos, raylib }:
pkgs.mkShell {
  name = "cave_test";
  packages = [ histos pkgs.emscripten ];
  RAYLIB_SRC = "${raylib}/src";
  CAVE_FONT = "${pkgs.cinzel}/share/fonts/truetype/Cinzel-Black.ttf";
}
