# Could Mesa's radeonsi drive the PS5's GPU?

A study only, from reading sources; nothing was built. Sources: Mesa 26.2.8 (radeonsi), PS5_Mesa a5d38ab (RADV on the PS5),
PS5_Vulkan 7f492b4 (its measurements). Line counts are `wc -l`; sizes of future work are estimates.

**Answer: yes, it looks possible, but keep the patched ps5-opengl driver (A) now.** Start radeonsi (B) only if the console probe or the
game shows a limit that A cannot fix. RADV has already proved the hard part on the console: compiler, state and tiling for this GPU.

## What radeonsi needs

It talks to the kernel only through `radeon_winsys.h` (1026 lines, 64 callbacks). The amdgpu version has 6687 lines.

| Part | Already there | Missing |
|---|---|---|
| Memory: create, map, release, addresses | `radv_ps5_bo.c` (584), `radv_ps5_platform.c` (1268) | reuse of small buffers (`pb_slab`), "is it busy" per buffer |
| Submitting | `radv_ps5_cs.c` (931): copies into a ring, fewer than 2^20 words each | buffer lists; flush in a thread (optional) |
| Fences | `radv_ps5_sync.c` (226) | `fence_wait`, fences between contexts |
| GPU description | fixes in `ac_gpu_info.c` for GFX1013 | the same values through `query_info` |
| Tiling | AMD's addrlib, chip revision 0x82; its layout is measured on the console | `surface_init`, as amdgpu's 133 lines |
| Shaders | ACO without LLVM works in radeonsi (`gfx/si_shader_aco.c`, `-Damd-use-llvm=false`) and, in RADV, on the console | little |
| Picture on screen | the EGL layer and ps5-opengl's scan-out code | a shared, tiled or linear, display image |

Good news: every AGC submission starts from reset state and cannot be chained. RADV had to learn to split its streams. radeonsi already asks
`cs_check_space` before a draw and otherwise starts a new command buffer with all state set again, so the winsys only has to say "full".

## What radeonsi itself would need

- **No legacy geometry shaders** (they hang). On GFX10 radeonsi uses them whenever transform feedback is on. Either no transform feedback
  with a geometry shader, or RADV's way through compute. Whether a legacy *vertex* shader with transform feedback runs is not known.
- **Tessellation:** AGC owns the ring registers; hand it the ring (`sceAgcDriverSetTFRing`, `sceAgcDriverSetHsOffchipParam`).
- From RADV: no integer dot product, RGB9E5 not as a target, the HTILE clear workaround, scratch through buffers, zeroed GTT memory,
  no performance counters, one graphics queue and no use of a separate compute queue.
- `drm-uapi` headers and stubs for `xf86drm.h`; no DRM file descriptor, no import or export of buffers.
- To check first: CP DMA and `WRITE_DATA`/`COPY_DATA` packets inside AGC submissions, register shadowing off, GPU hang detection,
  threads (`util_queue`, threaded context) without real thread-local storage in the eboot.

## Size and licences

About 3000 to 4500 lines of winsys, of which perhaps 2000 can come from RADV's files, and 500 to 1500 changed lines in radeonsi and
`amd/common`. radeonsi (72,000 lines) replaces a 19,000-line driver. RADV's PS5 winsys files and radeonsi are MIT; PS5_Vulkan and
ps5-opengl are GPL-3.0: facts from their notes are free to use, copied code makes the result GPL-3.0.

Order of work: (1) clear and read back through the winsys, (2) a triangle with ACO, (3) textures and mip levels, (4) our probe,
(5) scan-out, (6) the game. Stop after (2) if submissions behave differently from RADV's.

## Why A first

- A works on the console today and its patches are small, each with a switch. On the PC a draw costs about 2 µs of CPU, was 12.
- B's gain would be breadth (all formats tiled, DCC and HTILE, a mature state tracker, threaded context), not a proven speed-up: how
  fast the console's GPU and AGC take the work is unknown for both.
- What would change this: draw calls still too slow on the console, wrong pictures in several unrelated features, or the need for
  compressed render targets.
