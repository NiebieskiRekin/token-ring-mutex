{
  description = "token-ring-mutex";

  inputs = {
    nixpkgs.url = "https://channels.nixos.org/nixpkgs-unstable/nixexprs.tar.zst";
  };

  outputs = { self, nixpkgs }:
    let
      system = "x86_64-linux";
      pkgs = import nixpkgs { inherit system; };

      app = pkgs.stdenv.mkDerivation {
        pname = "token-ring-mutex";
        version = "0.1.0";

        src = self;

        nativeBuildInputs = with pkgs; [
          meson
          ninja
        ];

        configurePhase = ''
          meson setup build --prefix=$out
        '';

        buildPhase = ''
          ninja -C build
        '';

        installPhase = ''
          meson install -C build
        '';
      };

      dockerImage = pkgs.dockerTools.buildLayeredImage {
        name = "token-ring-mutex";
        tag = "latest";

        contents = [ app pkgs.tini ];

        config = {
          Entrypoint = [ "${pkgs.tini}/bin/tini" "-g" "--" "/bin/main" ];
        };
      };

    in {
      packages.${system} = {
        default = app;
        docker = dockerImage;
      };

      devShells.${system}.default = pkgs.mkShell {
        packages = with pkgs; [
          meson
          ninja
        ];
      };
    };
}