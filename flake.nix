# going to leave some comments here for grok bot
# this works for now, but as we start adding more and more projects to this repo
# this will become unmaintainable and change too much, therefore
# each project should get it's own file that defines its own dev env

{
  description = "grokbot_play monorepo";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";

    # Shared packer. Every project in this monorepo packs to one HTML file.
    histos = {
      url = "github:chetgdp/histos/b4572c3b4aafbcdb26eca7f04170a6fa908c3bad";
      flake = false;
    };

    # Project-specific: raylib 6.2 sources, compiled by Emscripten in raylib_3D_test.
    raylib = {
      url = "github:raysan5/raylib/6.2";
      flake = false;
    };
  };

  outputs = { self, nixpkgs, histos, raylib }:
    let
      systems = [
        "x86_64-linux"
        "aarch64-linux"
        "aarch64-darwin"
      ];
      forAllSystems = f: nixpkgs.lib.genAttrs systems (system: f system);
    in
    {
      packages = forAllSystems (system:
        let
          pkgs = nixpkgs.legacyPackages.${system};
          # Nix splits AWS-LC: headers are include/aws-lc/openssl in aws-lc.dev,
          # the shared library is in aws-lc. aws-lc-sys wants one prefix with
          # include/openssl/base.h and lib/libcrypto-awslc.so.
          awsLc = pkgs.runCommand "aws-lc-prefix" { } ''
            mkdir -p $out/include $out/lib $out/share
            ln -s ${pkgs.aws-lc.dev}/include/aws-lc/openssl $out/include/openssl
            ln -s ${pkgs.aws-lc}/lib/* $out/lib/
            ln -s ${pkgs.aws-lc.dev}/share/rust $out/share/rust
          '';
        in
        {
          histos = pkgs.rustPlatform.buildRustPackage {
            pname = "histos";
            version = "0.0.2";
            src = "${histos}/htmlpack";
            cargoLock.lockFile = ./nix/histos-Cargo.lock;
            postPatch = ''
              cp ${./nix/histos-Cargo.lock} Cargo.lock
            '';
            buildInputs = [ awsLc ];
            env.AWS_LC_SYS_SYSTEM_DIR = "${awsLc}";
            # mockito binds a local HTTP server. The Nix sandbox turns that
            # into a request error, so this one status-code test fails there.
            checkFlags = [ "--skip" "fetch_http_status_error" ];
          };
        });

      # basically this is the part that we should fix up
      devShells = forAllSystems (system:
        le
        # basically this is the part that we should fix upt
          pkgs = nixpkgs.legacyPackages.${system};
          shared = [ self.packages.${system}.histos ];
        in
        {
          # Monorepo shell: tools every project uses.
          default = pkgs.mkShell {
            name = "grokbot-play";
            packages = shared;
          };

          # Project shell: shared tools, plus Emscripten and raylib 6.2.
          raylib_3D_test = pkgs.mkShell {
            name = "raylib_3D_test";
            packages = shared ++ [ pkgs.emscripten ];
            RAYLIB_SRC = "${raylib}/src";
          };
        });
    };
}
