# Dev environment for cave_test.
# Enter with: nix develop .#cave_test
# Same raylib 6.2 + Emscripten as raylib_3D_test, plus two OFL fonts compiled into the wasm
# with #embed: Cinzel Black for the title and Libre Baskerville Bold for the body text.
{ pkgs, histos, raylib }:
pkgs.mkShell {
  name = "cave_test";
  packages = [ histos pkgs.emscripten ];
  RAYLIB_SRC = "${raylib}/src";
  CAVE_TITLE_FONT = "${pkgs.cinzel}/share/fonts/truetype/Cinzel-Black.ttf";
  CAVE_BODY_FONT = "${pkgs.libre-baskerville}/share/fonts/truetype/LibreBaskerville-Bold.ttf";
}
