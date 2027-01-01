<p align="center"><img src="sce_sys/icon0.png" width="160" alt="RS3 Native icon"></p>

<h1 align="center">RuneScape 3 Native for PS5</h1>

<p align="center">Runs Jagex's own Linux client of RuneScape 3 as a PS5 home-screen app.<br>
No Wine, no emulation, no PC needed while you play.</p>

> **Unofficial.** Not affiliated with or supported by Jagex or Sony. You need a PS5 that can run homebrew and your own
> Jagex account. I can't rule out that Jagex objects to this setup: use it at your own risk.
> This repository contains no Jagex files and no sign-in data.

**How to play:** you need a Jagex account and a PS5 that runs homebrew. [Install the app](#installing), start it and sign in. It gets
the game from Jagex itself; no game files are in this repository or in the app. Made with help from AI tools (Claude).

## Screenshots

Taken on a PS5. The character name is covered and the chat is cropped out. The game's graphics belong to Jagex.

| | |
|---|---|
| ![The desert, with the FPS counter at 97](docs/pictures/desert.jpg) | ![A farm, with the FPS counter at 100](docs/pictures/farm.jpg) |
| ![The app's own menu over the lobby](docs/pictures/menu.jpg) | ![The game's lobby](docs/pictures/lobby.jpg) |

## What works

| | |
|---|---|
| **Game** | Sign-in, lobby, playing, sound, graphics settings that stay |
| **Picture** | 720p up to 4K window sizes in the menu, 60 or 120 Hz; 1440p at 120 Hz is what is tested most |
| **Input** | DualSense, USB keyboard and mouse, on-screen keyboard |
| **Sign-in** | On the console, in the PS5's browser; choice of character, sign-out |
| **Updates** | New versions of the client are downloaded from Jagex by the app |

Tested on **one console with firmware 8.40**. Other firmware versions may work, but nobody has tried.

**Speed**, measured at 1440p and 120 Hz:

| Place | Frames per second |
|---|---|
| Quiet | 110 to 120 |
| More objects in view (about 1,200 to 1,550) | 70 to 87 |
| Very busy, camera far out (about 2,600) | 45 to 50 |

In busy places the client's own main thread is the limit. A shorter draw distance helps most.

## Controls

| Button | Does | With R2 held lightly |
|---|---|---|
| Right stick | Mouse pointer | |
| Left stick | Camera | |
| R1 | Left click | |
| R2, pressed fully | Right click | |
| R3 | Middle click | |
| L1 / L2 | Zoom (mouse wheel) | |
| Cross, Circle, Square, Triangle | Keys 1, 2, 3, 4 | Keys 9, 0, -, = |
| D-pad up, right, down, left | Keys 5, 6, 7, 8 | |
| Touchpad left / right | Enter / Space | |
| OPTIONS / CREATE | Esc / M | |
| L3 + R3 | On-screen keyboard | |
| **OPTIONS, held for 3 seconds** | **The app's menu** | |

The menu has the FPS counter, camera directions, window size, refresh rate, account and a list of the controls.
To change buttons, edit `/data/rs3-native/pad-mapping.properties`; it is read when the app starts.

## Installing

Download `RS3-Native-<version>-PS5.zip` from the [releases](https://github.com/MrGoodGuy2144/ps5-rs3-native/releases) and unpack it,
or [build the app](#building) yourself.

1. Copy the `PPSA84173` folder to `/data/homebrew/` on the console, so that your homebrew loader shows it on the home screen.
   ShadowMountPlus is what was tested.
2. Start the app and sign in. If Cloudflare checks whether you are human, **keep moving the mouse pointer until it has
   finished**; otherwise it may take you for a bot and start over.
3. The app restarts, downloads the client from Jagex (about 12 MB) and restarts again into the game. If it closes at one of
   these points, start it once more.

Nothing else has to be copied. An `env.txt` in `/data/rs3-native` is only needed to change settings for testing.

## Sign-in and your data

- The sign-in pages are Jagex's own, shown in the system's browser. **The app never sees your password.**
- Only the game session and the chosen character are saved, in `/data/rs3-native/signin.txt`. The tokens of your account are not.
- FTP cannot read that file on the tested console, but other homebrew with full access can.
- **Account → Sign out** in the menu deletes it. The PS5's browser may still remember your Jagex sign-in.
- Logs never contain sign-in values.
- Only Jagex accounts work, not the old RuneScape accounts.

## When something goes wrong

| Problem | What to do |
|---|---|
| The "Are you human?" check keeps starting over | Keep moving the mouse pointer until it has finished; it can take half a minute |
| The app closes after the sign-in or an update | Start it once more |
| A new version of the client does not start | Start the app again: it offers to go back to the version before |
| A crash | Look at the end of `/data/rs3-native/log.txt`. `RS3N_DEBUG=1` in `env.txt` logs more |

## How it works

The PS5 has the same kind of processor as a PC, so the client's code can run directly. What is missing is Linux around it:

1. **Loader** (`src/loader`, `src/ps5/core_*`): maps the client into the app's memory and connects each function it imports.
2. **Linux functions** (`src/ps5/files_*`, `net_*`, `threads_*`): files, network and threads, translated to what the PS5 offers.
3. **SDL2** (`src/ps5/sdl_*`): the part the client uses for window, input and sound, written for the PS5.
4. **OpenGL** (`driver/`): a native driver, [ps5-opengl](https://github.com/BlackBearRevived/ps5-opengl), with patches
   for speed and correct pictures. Nothing is translated to Vulkan.

The client's file is never changed. Only its copy in memory is adapted, where it reaches for Linux's thread storage.

More to read: [design and rules](docs/ps5-design.md), [graphics driver](driver/README.md),
[the functions the client uses](docs/imports.md).

## Building

On Linux, with clang, gcc, ninja, Python 3 and the usual build tools.

1. Get the driver's source and its release 1.0.5, as described in [driver/README.md](driver/README.md).
2. Run `make app`. The result is `dist/PPSA84173`.

`PGO=use make app` builds the driver around measurements of the running game, which makes it about 12 % faster per object.
That needs the preparation in [driver/README.md](driver/README.md#building-around-what-the-game-really-uses-pgo).

| Command | Does |
|---|---|
| `make app` | Builds the app for the PS5 |
| `make release` | Also makes the download for players, `dist/RS3-Native-<version>-PS5.zip`, with its checksum |
| `make test` | Runs all tests on the PC |
| `make pc` | Builds the loader for the PC, to try things without a console |

Some tests need an unpacked copy of the client in `.local/app`.

## Not done yet

- Old RuneScape accounts
- Tests on other consoles and firmware versions

## Credits

- [slx-ps5](https://github.com/ZackBeal/slx-ps5) by ZackBeal: the idea of loading Linux programs on the PS5 this way
- [ps5-opengl](https://github.com/BlackBearRevived/ps5-opengl) and ps5-native-app-boilerplate by BlackBearReloaded: graphics driver, app template and build tools
- [Mesa](https://mesa3d.org), on which the driver is based
- syobon-action-ps5 by Andrei Kvapil: origin of `src/ps5/egl_tls.c`
- [mimalloc](https://github.com/microsoft/mimalloc), [musl](https://musl.libc.org), [SQLite](https://sqlite.org),
  [SDL](https://libsdl.org) (headers), [OpenSSL](https://www.openssl.org), zlib, the Noto Sans font, and Mozilla's list of
  certificate authorities from [curl](https://curl.se/docs/caextract.html)

## License

[GPL-3.0-or-later](LICENSE). The parts in `third_party/` keep their own licenses.
RuneScape is a trademark of Jagex Ltd.
