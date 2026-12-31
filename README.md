# RuneScape 3 native client loader for PS5

Runs Jagex's unmodified Linux client as a PS5 homebrew app, without Wine. In development.
Unofficial; not affiliated with Jagex or Sony. No Jagex files are included. GPL-3.0-or-later.

Based on ps5-native-app-boilerplate and ps5-opengl (BlackBearReloaded) and slx (ZackBeal).

The OpenGL driver is ps5-opengl 1.0.5 (BlackBearReloaded, GPL-3.0-or-later, based on Mesa) with patches, see
`driver/README.md`. `src/ps5/egl_tls.c` comes from ps5-openwheels, based on syobon-action-ps5 by Andrei Kvapil.

## Loader (PC stage)

`src/loader` maps the client and its bundled OpenSSL into our own process and binds every import through
`src/loader/imports.def`. `scripts/build.sh` builds `build/rs3-loader`, `tests/run.sh` runs the tests,
`scripts/sandbox-run.sh NAME SECONDS normal|loader` runs the real client in an offline CPU-only sandbox
(unpack your own `rs2client.AppImage` to `.local/app` first). Measured import use: `docs/imports.md`.
