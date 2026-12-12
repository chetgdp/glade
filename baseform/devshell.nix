# Dev environment for baseform.
# Enter with: nix develop .#baseform
{ pkgs, histos, raylib }:
pkgs.mkShell {
  name = "baseform";
  packages = [ histos pkgs.emscripten ];
  RAYLIB_SRC = "${raylib}/src";
}
