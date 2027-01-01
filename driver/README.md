# The OpenGL driver of the app

ps5-opengl 1.0.5 by BlackBearReloaded (source commit ad0d38a, GPL-3.0-or-later, based on Mesa 26.2.8), as released, except for
four objects that are rebuilt with `patches/` and `psbc/`:

- `0001` to `0005`: faster draw calls, compressed textures and uploads; copied from the probe's branch (`probe-gl`, commit
  85b969c), where their tests and the switches (`PS5GL_FAST=<sum>` in env.txt) are described. Newer ones can be copied over them.
- `0009`: draws whose fragment shader only reads storage buffers join batches, as do multi-draws (switch 4096), and the GPU
  fetches every 8 and 16 bit vertex format (switch 8192). `psbc/vertex-formats.patch` adds those formats to the shader compiler.
- `0010`: the GPU resolves 4x float color and 4x depth (switch 16384).
- `0011`: strips and fans join batches, and less work per draw (part of switch 4096).
- `0012`: a depth copy no longer fails because the image has no stencil part; 4x to 4x depth copies on the GPU; shorter log.
- `0013`: the wait between drawing into an image and reading it uses a new number each time. It always waited for a 1, which could still be there from the last use: then the next draw read an unfinished image (flickering blocks).
- `0014`: every draw batch ends with a wait for its images, also for the display image and for images that are no textures (renderbuffers); before, a copy to the screen could overlap the next frame (part of switch 4096).
- `0015`: with `PS5_GLTHREAD=1` (GL calls run on a second thread, by Mesa) the program no longer waits for that thread when it
  maps a buffer to write, makes a fence or asks if a framebuffer is complete. `PS5_GLTHREAD_WAITS=1` switches only this off.
- `0016`: releasing the resources of finished draws fetches their counts ahead; `ps5_opengl_worker()` for the app's profile.
- `0017`: image copies (glCopyImageSubData) of plain color and depth images run on the GPU; they waited for it and copied by CPU (part of
  switch 16384). The driver's `memcmp` is ours (`src/ps5/egl_memcmp.c`): the console's took a tenth of its time.
- `0018`: with the second GL thread, that thread also shows the pictures (`ps5_opengl_run_later()` and the functions after it, used by
  `src/ps5/egl_show.c`; `PS5_GLTHREAD_SHOW=0` switches it off), and the program no longer waits at lasting buffer maps with
  explicit flushes and at new vertex arrays.
- `0019`: `0017` also for R11G11B10 and the other float formats the client's scene uses.
- `0020`: buffers and textures deleted by other contexts go only after the picture being made is done (a queued call may still bind
  them), a draw whose index buffer is missing is left out and logged, and Mesa's batch-wide locks are open while the GL thread shows
  a picture or waits for another context.
- `0021` (`PS5GL_FAST` bit 32768): the program's thread notes the vertex arrays and uniform buffers it binds, so that the GL thread
  fetches those of the next draws into the caches; shader packages are compared with their copies once, not at every draw; the
  youngest descriptor storage is used first; finished draws are fetched earlier before their release.
- `0022` (`PS5GL_FAST` bit 65536): the GPU also clears 4x depth buffers and framebuffers with several color targets; the log names
  every kind of clear that the CPU still does.
- `9001`: off-screen surfaces up to 3840x2160 in every screen mode, because the client's window is one (src/ps5/egl.c).

`make driver` (build.sh) makes `.local/gl-sdk`, and `make app` does it when needed. It needs two things, by default links:

- `.local/src-1.0.5` (or `GL_SOURCE`): the source with submodules and Mesa's generated headers in `build/mesa-host`
- `.local/gl105/ps5-opengl-sdk-1.0.5` (or `GL_RELEASE`): the unpacked release; its checksums are checked

In all archives some C library calls are renamed to `gldrv_*`; `src/ps5/egl_console.c` has them: memory comes from the program's
heap, direct memory is counted and limited, output goes to `/data/rs3-native/driver.txt`, settings come from env.txt, and giving
up ends in our log.

## Building around what the game really uses (PGO)

1. Build Mesa with counters in `.local/mesa/gen`: the meson options of ps5-opengl's `toolchain/build-mesa-ps5.sh`, then
   `-fprofile-instr-generate` added to the compiler flags in `build.ninja` (given to meson it spoils its checks).
2. `PGO=gen make app`. This app is slower and writes `/data/rs3-native/driver-counts.bin` once a minute.
3. `tools/console/profraw.py build/llvm-pie.elf driver-counts.bin x.profraw`, with the ELF of exactly that build, then
   `llvm-profdata merge -o .local/pgo/driver.profdata x.profraw`.
4. Mesa again in `.local/mesa/use`, now with `-fprofile-instr-use=<that file> -Wno-profile-instr-unprofiled`, and
   `PGO=use make app`.
