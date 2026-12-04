# Dev environment for raylib_3D_test.
# Enter with: nix develop .#raylib_3D_test
{ pkgs, histos, raylib }:
pkgs.mkShell {
  name = "raylib_3D_test";
  packages = [ histos pkgs.emscripten ];
  RAYLIB_SRC = "${raylib}/src";
}
