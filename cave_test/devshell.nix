# Dev environment for cave_test.
# Enter with: nix develop .#cave_test
# Same raylib 6.2 + Emscripten as raylib_3D_test, plus ET Book (MIT, Edward Tufte /
# github.com/edwardtufte/et-book, from nixpkgs#et-book), compiled into the wasm with #embed.
# Title: et-book-bold-line-figures.ttf. Body starts as et-book-roman-old-style-figures.ttf
# (the notes-site look); if the roman is too thin as a shadow, we switch to bold.
{ pkgs, histos, raylib }:
let
  et = "${pkgs.et-book}/share/fonts/truetype";
in
pkgs.mkShell {
  name = "cave_test";
  packages = [ histos pkgs.emscripten ];
  RAYLIB_SRC = "${raylib}/src";
  CAVE_TITLE_FONT = "${et}/et-book-bold-line-figures.ttf";
  CAVE_BODY_FONT = "${et}/et-book-roman-old-style-figures.ttf";
}
