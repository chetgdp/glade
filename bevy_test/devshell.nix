# Dev environment for bevy_test.
# Enter with: nix develop .#bevy_test
# Bevy itself comes from crates.io through cargo (Cargo.toml + Cargo.lock), not from Nix.
# nixpkgs rustc already ships the wasm32-unknown-unknown std, so no toolchain overlay is needed.
# wasm-bindgen-cli must equal the wasm-bindgen pinned in Cargo.toml (=0.2.130); bump both together.
{ pkgs, histos }:
pkgs.mkShell {
  name = "bevy_test";
  packages = [
    histos
    pkgs.rustc
    pkgs.cargo
    pkgs.lld
    pkgs.wasm-bindgen-cli_0_2_130
    pkgs.binaryen
  ];
}
