{
  description = "flake for github:lavafroth/sea-beluga";

  outputs =
    {
      self,
      nixpkgs,
      ...
    }:
    let
      forAllSystems =
        f:
        nixpkgs.lib.genAttrs nixpkgs.lib.systems.flakeExposed (system: f nixpkgs.legacyPackages.${system});
    in
    {
      packages = forAllSystems (pkgs: {

        default =
          let
            cflags = "-s -O2 -Wall -Wextra -Wformat=2 -Wshadow -Wconversion";
            version = "0.1.0";
          in
          pkgs.stdenv.mkDerivation {
            name = "sea-beluga";
            inherit version;
            inherit cflags;

            doCheck = true;

            src = ./.;
            buildInputs = with pkgs; [
              mpv
              stdenv.cc.cc.lib
              pkg-config
            ];

            buildPhase = ''
              $CC -o ./beluga.so ./beluga.c $(pkg-config --cflags mpv) -shared -fPIC -pthread $cflags
            '';

            # checkPhase = ''
            #   $CC ./tests/tests.c -o testrunner $cflags
            #   ./testrunner
            # '';

            installPhase = ''
              mkdir -p $out/bin
              mv beluga.so $out/bin/beluga.so
            '';
          };
      });

      devShells = forAllSystems (pkgs: {
        default = pkgs.mkShell {
          buildInputs = with pkgs; [
            stdenv.cc.cc.lib
            clang-tools
            mpv
            pkg-config
            # clang
            # llvmPackages.lldb
          ];
        };

      });

    };
}
