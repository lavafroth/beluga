# Beluga

Sync video playback on Linux desktops with `mpv`.

## Build

```sh
nix build
```

Copy `./result/bin/beluga-server` to your broker server.

## Server

```sh
./beluga-server 8001 SECRETZ
```

## Client

```sh
mpv bigbuckbunny.mkv --script=./result/bin/beluga.so \
--script-opts=beluga-server=server.lol:8001,beluga-secret=SECRETZ
```

Replace

- `server.lol` with the server
- `8001` with the port you had set
- `SECRETZ` with the joining code the server was started with
