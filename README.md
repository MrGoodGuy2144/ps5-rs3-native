# RuneScape 3 native client loader for PS5

Runs Jagex's unmodified Linux client as a PS5 homebrew app, without Wine. Works on a PS5 with firmware 8.40; nothing else was tried.
Unofficial; not affiliated with Jagex or Sony. No Jagex files are included. GPL-3.0-or-later.

Based on ps5-native-app-boilerplate and ps5-opengl (BlackBearReloaded) and slx (ZackBeal).

The OpenGL driver is ps5-opengl 1.0.5 (BlackBearReloaded, GPL-3.0-or-later, based on Mesa) with patches, see
`driver/README.md`. `src/ps5/egl_tls.c` comes from ps5-openwheels, based on syobon-action-ps5 by Andrei Kvapil.

## On the console

Everything lives in `/data/rs3-native`. Hold OPTIONS for 3 seconds for the app's own menu.

- **Sign-in** (`src/ps5/signin.c`): Jagex's pages in the system's browser. Only the game session and the character are kept,
  in `signin.txt`, readable only by the app. The password never reaches the app, and the account's tokens are not stored.
  Only Jagex accounts work, not old RuneScape accounts.
- **Updates** (`src/ps5/client.c`): the client is compared with the checksum Jagex names and downloaded from Jagex when it differs.
- **Still to be copied by hand**: `client/lib/libcrypto.so.1.1` and `libssl.so.1.1`, from Jagex's own package.
- **Build**: `PGO=use make app`, see `driver/README.md` for the graphics driver; tests: `tests/run.sh`.

## Loader (PC stage)

`src/loader` maps the client and its bundled OpenSSL into our own process and binds every import through
`src/loader/imports.def`. `scripts/build.sh` builds `build/rs3-loader`, `tests/run.sh` runs the tests,
`scripts/sandbox-run.sh NAME SECONDS normal|loader` runs the real client in an offline CPU-only sandbox
(unpack your own `rs2client.AppImage` to `.local/app` first). Measured import use: `docs/imports.md`.
