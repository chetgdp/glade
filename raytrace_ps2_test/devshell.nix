# Dev environment for raytrace_ps2_test.
# Enter with: nix develop .#raytrace_ps2_test
{ pkgs, histos, raylib }:
pkgs.mkShell {
  name = "raytrace_ps2_test";
  packages = [ histos pkgs.emscripten ];
  RAYLIB_SRC = "${raylib}/src";
}
