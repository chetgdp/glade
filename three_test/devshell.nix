# Dev environment for three_test.
# Enter with: nix develop .#three_test
# three.js itself comes from npm through bun (package.json + bun.lock), not from Nix.
{ pkgs, histos }:
pkgs.mkShell {
  name = "three_test";
  packages = [ histos pkgs.bun ];
}
