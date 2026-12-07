# How the port works

Drakengard 3 is an Unreal Engine 3 game. Its PPU executable (30,134
functions) is translated to C++ by ps3recomp's lifter and compiled into
`dod3`; its 40 SPU programs and two raw SPURS jobs are lifted the same way.
The PS3's system libraries are ps3recomp's HLE implementations, and the RSX
command stream goes through the toolkit's draw engine to Direct3D 12, Metal
or Vulkan. What this repository adds is the port: the runner, the pieces of
the game's own code done natively where the lifted version was too slow, the
settings menu, the installer, and the toolkit changes in the `ps3recomp/`
fork. The `decomp/` submodule adds hand-written bodies for some of the
busiest lifted functions ([below](#native-bodies-the-decomp)). The same
code is built for Windows, macOS, Linux, Android and, as a homebrew title,
the PlayStation 5 ([ANDROID.md](ANDROID.md), [CONSOLES.md](CONSOLES.md)).

## The runner (`src/main.cpp`)

- **Boot.** The guest address space is one flat 4 GB mapping (reserved on
  Windows and committed on first touch by a vectored exception handler, so
  any 32-bit guest pointer is valid). The EBOOT's ELF is loaded, the lifted
  function table and the HLE handlers registered, the title's defaults set,
  and the entry OPD dispatched. On macOS the guest runs on its own thread
  and the frame clock takes the main thread, which AppKit needs.
- **The frame clock.** The RSX has no vblank interrupt here, so a host
  thread synthesises it: it ticks vblanks and flips at the vblank rate,
  drains the GCM FIFO on every tick (the FIFO walker; the sync labels the
  game waits on are written by that drain), and presents a frame when the
  guest flips. Between ticks the walker sleeps until a guest `usleep`
  kicks it, so a render thread polling a label is answered in microseconds
  rather than a sleep later. The render thread's own fence poll
  (`func_008B0C70`) sleeps until the next label write or drain instead of
  its 200 µs.
- **Frame rate.** `DOD3_FPS=n` replaces `UEngine::GetMaxTickRate` in the
  function registry so it returns n (the game's own smoothing, a 300-frame
  running average clamped to 22-30 fps, is bypassed) and runs the vblank at
  8n Hz so a late frame is late by a millisecond, not a vblank. Three of the
  title's rules that only hold at its own rates are corrected: gravity in
  the part of a 1/60 s step left over by a frame is weighted as the step's
  move is (`src/patches/pawn_step.cpp`; jumps lost height above 60 fps),
  and a projectile past its range, which the title gives 10 ms to live on
  every update, is let run out (`src/patches/projectile_expiry.cpp`; above
  100 fps it never ended, and the dragon's homing volley, which waits for
  one to end, did not fire); and the Intoner gauge's drain, a frame's share
  of which the title cuts to a whole number, keeps what was cut off for the
  next frame (`src/patches/gauge_drain.cpp`; the gauge lost 150 a second at
  30 fps, 120 at 60, 90 at 90, and nothing above 150).
- **Movies.** With no render commands to run, Unreal's rendering thread
  ticks the Bink player itself, at most `GRenderingThreadMaxIdleTickFrequency`
  times a second: 40 in this title. A 29.97 fps movie's frames, each shown
  at the first tick after it is due, came out 25, 25 and 50 ms apart. While
  a movie plays (the renderer counts the uploads of its planes) the port
  sets that rate to 1000 and the frames come 33.4 ms apart; the rest of the
  time it is the frame-rate cap. `DOD3_RENDER_TICK_HZ=<hz>` holds it at one
  value (40 is the title's).
- **Loading screens.** A chapter's packages come in through Unreal's async
  loader, which runs once a frame, for 5 ms at most, and gives the frame up
  whenever the read it needs next has not come back; the rest of the frame
  the game thread sleeps in the limiter. So a loading screen lasted a number
  of frames, not an amount of work: 265 for the first chapter's, which is
  4.5 s at 60 fps and 9 s at the console's 30. While no scene is drawn and
  packages are pending, the port spends the limiter's sleep in the loader
  (`src/patches/load_idle.cpp`): that screen takes 2.7 s, and the frame rate
  is what it was. `DOD3_LOAD_IDLE=0` turns it off.
- **Out of focus.** `DOD3_UNFOCUSED=pause` stops the frame clock, holds the
  audio mixer and freezes the guest clocks (`mftb`, the system time, the SPU
  decrementer, RSX timestamps: ps3recomp's `sys_timer.c`), so the game never
  sees the pause as a hitch; `mute` plays silence.
- **Title defaults** the game needs from the runtime, set in `main()`: the
  GCM window moved to 0x8F000000 (the game maps its own memory over the
  default), FIFO resync off, NV0039 on subchannel 1, SPURS job chains run
  synchronously with their completion events off, the PhysX taskset at its
  hardware contention of 3, a wider memory window, the point-light shaft
  mask clamped (`RSX_FP_SAT_ALPHA`), the sound threads at high priority.

## Guest memory

The lifted code reads and writes guest memory through one lookup in a
64 KiB-page table and one branch (`ppu_vm_fast.h`); pages that need the full
path (watched, unmapped) clear their bit. Textures the engine has uploaded
are write-watched: the 4 KiB pages under them are made read-only, a write
faults and marks them, and a texture is re-hashed only when a page under it
was written (RPCS3's method). The vertex cache is validated the same way.

## The lifted code

As the lifter first writes it, every guest register is a slot of the
register file in memory and every call goes through that memory, which
leaves a compiler little to do. What is done about it is in the lifter
(`ps3recomp/docs/PPU_RECOMP.md` has the detail and the switches):

- a function's registers are C locals, written back to the register file
  before a call only where they changed and something reads them: 10.1
  million stores at the game's 450,000 calls and returns became 3.7
  million. The CR fields and the carry are locals of their own, so a
  compare and the branch after it are a compare and a branch;
- the saves of a prologue, and any run of loads and stores off one
  register, share one test of the page table (687,000 accesses in 88,000
  runs);
- the AltiVec operations a compiler made scalar loops of are one SSE helper
  each. The unaligned load, `lvlx`, was 190 instructions and a dozen
  branches as a loop over its bytes and is a table-driven shuffle; the
  collision tree walk (`func_012B32C8`), which is made of them, went from
  10,000 instructions to 3,700;
- on Windows the lifted units are built without thread-local guards
  (`/Zc:tlsGuards-`): the tail-call trampoline is a thread-local read after
  a call.

A lift can be made to check all of this while the game runs
(`PPU_NV_VERIFY=1`, see [DEBUGGING.md](DEBUGGING.md)).

The lifted code is compiled for x86-64-v3 (AVX2, FMA, BMI2), where a PowerPC
`fmadd` is one fused instruction. The NoAVX2 download is the same code
compiled for x86-64-v2: there an `fmadd` is a call to the C runtime's
`fma()`, which gives the same result with or without the instruction, and
the AltiVec helpers work with SSE4.1 alone
([BUILDING.md](BUILDING.md#the-noavx2-build)). Either program checks the
processor before anything else of it runs.

## Native fast paths

Where the lifted code was the bottleneck, the function runs natively, with a
check mode that runs both and compares:

| What | Where | Check |
|---|---|---|
| The garbage collector's reachability pass (`func_00EE6538`): a statement-for-statement translation; phase 2 on 8 worker threads; the periodic purge moved into the frame limiter's sleep | `src/patches/gc.cpp`, `src/patches/gc_native.cpp` | `DOD3_GC_NATIVE=check` |
| ShaderPatching's LZF decoder (an SPU job run ~200 times a frame on the render thread): the copy loops, whole tokens, and a memo of decoded shaders | `src/patches/spu_hooks.c` | `DOD3_SPU_NATIVE_CHECK=1` |
| MultiStream's DSP biquads (half of the audio SPU task) | `src/apu/msdsp_hooks.c` | `DOD3_SPU_NATIVE_CHECK=1` |
| The MP3 decoder MultiStream loads from the console's firmware: a native decoder (`src/apu/mp3dec.c`) behind a stand-in image of our own that the runtime serves in its place | `src/apu/mp3_native.c`, `tools/make_spu_overlays.py` | `DOD3_MP3_CHECK=1` |
| The package inflate the game sends to an SPU zlib task through a SPURS LFQueue | `src/patches/edgezlib.cpp` | each chunk's Adler-32 |
| The package loader's reads (`FArchiveAsync::Serialize`, millions in a load): bytes already in the precache buffer are one `memcpy`, the linker's `Serialize` goes straight to it, and a name reference is read in one step; anything else runs the lifted functions | `src/patches/archive_native.cpp` | `DOD3_ARCHIVE_NATIVE=0` |
| The SPURS queue and the LFQueue's push, written to do what libsre's do to the queue, store for store (the HLE's own were not enough for this game; up to 0.6.0 they were libsre's code, lifted at build time) | `src/kernel/spurs_queue.cpp`, `src/kernel/spurs_lfqueue.cpp`, `src/kernel/sre.h` | a build with `-DDOD3_FW_LIBSRE=ON` holds libsre's too: `DOD3_LIBSRE_CHECK=1` compares them, `DOD3_LIBSRE=fw` plays on libsre's |

Hooks into lifted SPU code are declared in `tools/lift_spu.sh`
(`--native-hook`): a hook is called first thing in a lifted function and
either does its work or falls through.

The same script lists the function entries the lifter does not find by
following branches (`seed`): functions reached only through a pointer in a
table. SPU code with no translation is not lost. The runtime interprets it
from the local store until it reaches a lifted address, some fifty to a
hundred times slower, and `[spu-smc]` in the log names the place and counts
the instructions. One of PhysX's contact functions (`spu_0020`, 0xDF90) ran
that way up to 0.6.0, about fifteen times a second in a battle.

Six of the SPU programs, the physics tasks, have a second form
(`--regions` in `tools/lift_spu.sh`, `ps3recomp/tools/spu_regions.py`). The
lifter writes one C function per branch target and keeps every SPU register
in the context; this form compiles a whole SPU function, from a call target
to its returns, into one C function with the registers in locals, and does
the SPU's single-precision arithmetic in the host's own: the rounding mode is
set to round toward zero with denormals as zero while such code runs, which
gives the SPU's result bit for bit except at the top of the range, where the
exact integer path is taken. It is two to five times as fast as the lifted
form. It needs AVX2 and FMA: on a processor without them, in a NoAVX2 build
and with `PS3_SPU_REGIONS=0` the lifted code runs instead.

## Native bodies (the decomp)

Where a hot function's cost is the lifted form itself -- one line of C++ an
instruction, the guest's registers and memory as the lifter keeps them -- it
can have a hand-written body: C++ that does what the lifted code does, to
the bit, in less time. It is not a matching decompilation; the measure is
the same results. The bodies are the
[dod3-decomp](https://github.com/soyjxck/dod3-decomp) repository (MIT), the
`decomp/` submodule, built in with `-DDOD3_DECOMP=ON`
([BUILDING.md](BUILDING.md#native-bodies-the-decomp)). 0.7.3 builds 250 of
them, mostly the script interpreter, animation and skeletal meshes,
particles, actors and pawns, collision, lights and shadows, and the render
thread's passes and draw state; every release is built with them.

- **The hook.** At configure time the submodule's `tools/gen.py` writes a
  copy of the lift in which each function with a body is renamed
  `func_<addr>_lifted`, and a hook `func_<addr>` in its place
  (`src/cpu/decomp.h`): it runs the native body, the lifted one, both
  compared, or either by turns with the clock on them, as `DOD3_DECOMP`
  says (`src/cpu/decomp.cpp`, [DEBUGGING.md](DEBUGGING.md#the-native-paths-and-their-checks)).
- **One text, two functions.** A body is a template over the memory it
  uses: `MemDirect` is guest memory itself, with no page test, and is what
  runs; `MemOverlay` reads guest memory through, and keeps its writes in, a
  buffer of its own, and is what the check runs, so a wrong body shows and
  does no harm.
- **The check.** `DOD3_DECOMP=check` runs the native body and a generated
  copy of the lifted one, each on an overlay of its own, from the same
  registers and over one picture of guest memory, and compares every byte
  either would have written outside the dead stack and the result
  registers; then the lifted function runs for real. A body is built only
  once it has been through the check over the game's missions without a
  difference; the rest are marked `state=wip` and left out.
- **What it gave**, uncapped in the chapter 1 battle: on a Steam Deck about
  114 frames a second against about 72 without the bodies; the Linux NoAVX2
  build about 88, against 52.6 in 0.7.2.

## Rendering

The draw engine (`ps3recomp/libs/video/rsx_draw_engine.c`) decodes the RSX
register file into draws and hands them to a backend: `rsx_d3d12_engine.c`,
`rsx_metal_backend.m`, `rsx_vulkan_engine.c`. Shaders are decompiled to HLSL
and compiled by each backend (DXBC with a disk cache; MSL through SPIR-V;
SPIR-V). What this game needed from the engine:

- **Snapshots** of a target that is read while it is drawn into (the heat
  haze samples the scene ~95 times a frame): kept incrementally, by
  redrawing only the draws since the last snapshot with a copy shader.
- **Occlusion queries** with their GPU round trip before the fence the game
  waits on (without it, objects flicker and are culled). The frame goes to
  the GPU in pieces while it is recorded (`RSX_SUBMIT_EVERY`, 256 records),
  so the round trip waits for the end of the frame's work, not all of it.
- **Internal resolution** (`RSX_SCALE`): every target is scaled except the
  small ones (the colour-grading lookup table is built texel by texel from
  WPOS), with viewports, scissors, clears, occlusion counts and WPOS scaled
  per pass by the target it draws into.
- **MSAA**: multisampled twins of the full-size scene targets, resolved
  before anything reads them; **FXAA** and the supersampling blit are
  present passes (`rsx_present_passes.h`).
- **Live changes**: the settings page asks the engine to re-read the display
  settings; a new scale remakes every target under the same handle.
- **Memory by the block**, for a level's first frame, which brings some 500
  textures and 25 MB of vertices at once. A texture is placed in a 64 MB
  heap and a vertex-cache buffer is a range of a 32 MB mapped page (D3D12;
  the Vulkan engine sub-allocates its device memory), where each used to be
  an allocation in the driver; and what a submit stages is a chain of 16 MB
  chunks, where it used to be one arena grown by copying it out of
  write-combined memory. That frame went from 0.84 s to 0.2 s, the
  renderer's share of it from 0.68 s to 0.07 s.
- **Pipeline states built ahead**: a blended draw whose pipeline state the
  driver is still compiling is skipped, so the first sight of an effect came
  in late. An opaque draw waits for its state instead: the game lays its
  scene's depth down first, so a skipped opaque draw left its mesh black
  (the clear showing through where the depth test kept the background out)
  for as long as the build took -- on an empty cache, Zero's cape for the
  first 15 frames of the first fight.
  The D3D12 engine records every state it builds in
  `cache/dxbc/pipelines.bin` (the programs by checksum, the state's values)
  and builds the listed ones on low-priority threads at start-up. A Windows
  release ships `shaders/dxbc` as its `cache/dxbc`: the bytecode and the
  list that a sweep of the whole game recorded (every part the book opens,
  chapters, branches, requests and DLC, played and with its cutscenes run),
  with what the test runs since met that the sweep had not (1,784 programs,
  2,130 states). A player's machine then compiles no shader the list holds,
  and builds the states before they are needed; a player's sessions add what
  the list missed. `tools/shader_cache.py` builds the
  bytecode cache from shader dumps (`PS3RECOMP_SHADER_DUMP`) and checks and
  merges lists. The builders themselves find the cache's programs (each
  file's header names its checksum), reading the files in parallel: on a
  first start every file's first open is slow, an antivirus reading it,
  and the 1,717 read one after another by the thread that starts the
  engine had kept the window black for 6 to 8 s (the first picture at
  8.2-8.9 s after the start; read by the builders, 0.8 to 1.0 s, the first
  picture at 2.4-2.6 s). The engine reports its progress through the
  toolkit's `rsx_warmup.h`, and the host overlay draws it as a "Preparing
  shaders" bar (`src/ui/warmup_bar.cpp`) once the builds have gone on for
  0.75 s and more than a second is left at their pace: with the driver's
  own cache cold the warm-up takes about 8 s at the start, and the bar is
  up over the black frames, the "Now Loading..." and the
  downloadable-content check; with it warm (1.6 s on a first start, 0.7 s
  after) there is no bar. Esc skips the rest (`DOD3_SHADER_BAR=0` leaves
  the bar out). The bar's drawing uses only ImGui and the launcher's look,
  so another platform's layer, or its launcher's footer (the compact form),
  draws the same.
- **The cache made again without playing**: both lists above hold what the
  decompilers made, so a decompiler change leaves them stale. The draw
  engine also records what the game gave -- each pipeline's programs and
  every input to the decompilers, in `cache/dxbc/guest_pipelines.txt` and
  `guest_programs.bin` -- and a start with `RSX_GUEST_REBUILD=1` translates
  that list again with the current code, compiles it and exits (the sweep's
  1,897 pipelines: 22 s). `tools/shader_cache.py remap` then carries over
  the states only play adds (multisampled builds, snapshot copies). The
  guest list holds the game's own programs, so it stays out of the
  repository and the release; the maintainers keep the sweep's, add to it
  the lists their test runs record (each run's cache holds one), and refresh
  `shaders/dxbc` from it when the decompilers change or a run meets a
  pipeline it lacks. The post-processing composite has a form per setting
  (its translation, the override, the override with `POSTFX_HIGH`), so the
  list is rebuilt once for each.
- **The title's own version of a shader** (`RSX_FP_OVERRIDE_DIR`): a
  fragment program with a file named after its structure id
  (`<fp-struct>.hlsl`; `RSX_PIPE_LOG=1` names them) is drawn with that file
  instead of its translation, written against the translation's bindings.
  The port ships one, `shaders/override/a3e8d0b0476b7c09.hlsl`, the engine's
  depth-of-field and bloom composite (UberPostProcessEffect): the game
  blends a quarter-size blur and bloom over the full-size scene by a focus
  alpha, which at 4K stretched those layers twelvefold and left sharp detail
  showing through half-defocused areas. Under `POSTFX_HIGH`
  (`RSX_FP_OVERRIDE_DEFINES`, Post-Processing Quality High) the layers are
  read with a cubic B-spline above 1280x720 and the sharp scene is softened
  by how far out of focus it is; without it the file is the translation as
  it is. `src/main.cpp` hands the folder to the renderer (beside the
  executable, or the app's Resources) when High or HDR is on at start;
  `tools/make_postfx_override.py` writes the file again from a translation
  dump when the decompiler changes, and its DXBC ships with the cache.
- **HDR** (`RSX_HDR`; Picture Settings in the launcher and the in-game
  settings; since 0.6.0): the title draws an SDR picture, and the HDR is
  made from two things, that picture and the light the title clipped. Where
  the display has HDR on -- D3D12: DXGI's colour space for the output under
  the window, read with Windows' SDR white level and the display's peak by
  `rsx_hdr_display.c`; Vulkan: the same, with the surface's HDR formats;
  Metal: the screen's EDR headroom -- the swap chain is scRGB FP16 (Vulkan
  falls back to HDR10, BT.2020 and the PQ curve, where the driver has no
  scRGB; Metal is extended linear sRGB). The present pass
  (`kPresentHdrHLSL` in `rsx_present_passes.h`; on Metal its MSL in
  `rsx_metal_backend.m`) decodes each pixel of the frame with a 2.2 power,
  what an SDR display shows it with (`RSX_HDR_GAMMA=srgb`: the sRGB curve,
  which is how Windows composes an SDR window and lifts its shadows), and
  scales it to the paper white: `RSX_HDR_WHITE` nits, else 203 (BT.2408's
  reference white), `windows` for Windows' SDR content brightness; on Metal
  the system's SDR white. Each pixel is resolved before the pass filters to
  the window's size.
  The highlights come from the override above, which `src/main.cpp` hands
  over when HDR is on at start. For each pixel it works out an HDR version
  (`hdr_graded`, after the way Luma's Unreal Engine 3 ports grade): the
  scene and its bloom through the title's own encode with nothing clipped,
  decoded with the same 2.2; where the brightest channel is at most three
  quarters of white that is the SDR pixel, and a brighter one is scaled down
  into the last quarter on a smooth shoulder, graded through the title's
  colour table there and scaled back up, so the grade's colour is kept and
  the light above white is not lost. Its second output writes that to a
  host-only plane, which the pipeline gets as a second target only while
  HDR is on (`RSX_HDR_HIGHLIGHTS=0`: never). On D3D12 and Vulkan the plane
  is packed, two 32-bit words a pixel (R32G32 uint,
  `RSX_HDR_PLANE_PACKED`): the HDR colour as RGB9E5 and the 8-bit colour
  that went to the frame. The present shows the plane's colour where the
  frame still holds that colour, within a few levels (so the HUD and menus
  drawn over it stay at the paper white), and keeps as much of the bright
  light's own hue as `RSX_HDR_HUE` says, 0 to 1, default 0.5: between the
  frame pixel's colour at the plane's luminance (the SDR picture's
  whitening, 0) and the plane's colour (1). Above a shoulder at a third of
  the peak (at least the paper white, at most nine tenths of the peak) the
  brightest channel rolls off toward the peak on the PQ curve, the hue
  kept; the peak is `RSX_HDR_PEAK` nits, else the display's. On Metal the
  plane is FP16 (the frame's colour, and how many times brighter the HDR
  version is), there is no hue setting, and the roll-off starts at half the
  peak, or at the paper white if that is higher; Metal binds attachments
  per pass, so there those draws get a pass of their own.
  `RSX_HDR_DEBUG=1` shows the plane as bands of brightness. The settings
  are read again when a settings page changes them, and the display is
  checked again as the game runs (HDR switched in Windows, the window
  moved). The temporal upscalers and frame generation are given the HDR
  picture (in their HDR modes); FSR 1.0 is not used while HDR is on.
- **Upscaling** (`RSX_UPSCALE`, D3D12): the scene is drawn smaller than the
  frame (`RSX_SCALE` stays the frame's size, `RSX_UPSCALE_QUALITY` the
  fraction), and the title's composite (the first draw of a frame into the
  display buffer: unblended, without depth, reading a target of the scene's
  size) is where the two sizes meet: the upscaler makes the full-size
  picture from it, and every draw after it, the title's interface, is drawn
  at the frame's size, as a menu or a movie is. FSR 1.0 works on one frame
  (`ps3recomp/third_party/fsr1`). The others are temporal: the draws of the
  title's view get a sub-pixel offset that changes every frame (the port
  tells the engine which vertex constants hold the view's matrix,
  `rsx_view_constants_set`), and the upscaler is given the scene, its depth
  and each pixel's motion. The title renders no motion, so the engine makes
  the camera's from the depth and the two frames' matrices, and a moving
  surface's own by running its vertex program on this frame's constants and
  on the last's. The engine has an accumulation of its own (`taa`); FSR, XeSS
  and DLSS are the vendors' libraries, loaded from beside the executable
  when they are there (`rsx_upscalers.h`; DLSS only in a build configured
  with NVIDIA's SDK). With HDR on they are given the HDR picture.
- **Frame generation** (`RSX_FRAMEGEN=fsr`, D3D12): the window's swap chain
  is the FidelityFX library's, which shows a frame of its own making between
  each two the engine presents. It is given the frame's depth, motion and
  view, so a temporal upscaler runs while it is on (FSR at the frame's own
  size when none is chosen). It is also given the frame as it was before the
  game drew its interface, which is the picture it moves; the interface it
  finds by comparing the two. The game goes on drawing its scene under a
  loading screen and under a fade, behind a black layer of the interface,
  and a hidden scene must not be that picture (where it is as black as the
  cover the library sees no interface, and a generated frame showed what
  was there a frame before): when the interface has changed the scene
  nearly everywhere, the frame itself is handed over. Not in exclusive full
  screen.
- **ReShade** (`RSX_RESHADE`, D3D12; `rsx_d3d12_engine.c`, "ReShade"):
  ReShade works in the swap chain's Present, and its Generic Depth add-on
  takes, of the depth buffers about the back buffer's size and shape, the
  one the most vertices were drawn against. Three things defeated it: the
  game clears its scene depth between its world and its foreground groups,
  so at Present the buffer holds the foreground at most; the buffer is the
  internal resolution's size, not the window's, with the picture placed in
  the window by the present layout (bars when the shapes differ); and with a
  frame cap the present is made on a thread of its own while the walker
  submits the next frame to the same queue. When a loaded module exports
  `ReShadeRegisterAddon` (`auto`, the default) the engine: holds a
  submit while the present before it is still waiting its turn (waited for,
  not hurried, so the pacing stays); leaves frame generation and the encoder
  thread off; keeps the scene's depth before the clear, as for the temporal
  upscalers; and before each present draws it into a host-only `D32_FLOAT`
  target of the back buffer's size, placed by the present layout's viewport
  and rectangle, far in the bars and in frames without the scene. The depth
  is written reversed (1 near, 0 far), ReShade.fxh's default. The depth is
  one strip of four vertices, followed by two draws of instanced points
  (dropped before rasterisation) that bring the target's vertex count above
  everything else the frame drew: three draws, because the add-on weighs a
  target drawn fewer than three times by its draw count. So the game's own
  depth buffers lose to it whatever their size.
- **A host overlay** (`rsx_overlay_set`): the port's own layer over each
  presented frame, drawn with the backend's objects after the frame is in
  the window (D3D12 so far): the trophy pop-ups, the performance read-out
  (`DOD3_PERF_OVERLAY`), the "Preparing shaders" bar, the photo mode's
  panel, and the game's message
  dialogs, which the console's system software draws and the HLE only
  answers (`msgdialog_host.h`; the game's disc read error is one, a dialog
  without buttons that stays). Each is logged as a `[msgdialog]` line;
  where the layer has not drawn one that stays three seconds after it
  opened (Vulkan, or no frame yet), it goes into the system's message box
  on Windows, Linux and Android, and on macOS and the consoles the log alone
  has it. With an HDR back buffer
  it draws into an RGBA8 target that is then laid over the frame at the
  paper white, so the overlay sees one format either way.

The replay tool (`rsx_replay`) replays captured command streams
(`RSX_CAPTURE`) headlessly through the engine: the rendering regression.

## The settings menu

The game's own Settings menu gains Graphics Settings, System Settings,
Advanced Graphics and Picture Settings. The menu is UnrealScript in `SQEX03GAME.XXX`;
`tools/menu_patch.py` rewrites 60 script functions of the 1.01 update's
package (the root list, an unused page the title shipped with its layout,
the title's page chain for skip intro, the camera for the field of view, the
aspect ratio and the free camera, the camera stick, the HUD's full-screen
layers for a wider view, the title menu's and the Select menu's Quit
entries) and records them as edits of the
original functions in `src/patches/menu_patch_data*.h`: ranges copied from the
original body plus the new bytes. Nothing of the game's bytecode is in the
repository.

At boot, `src/patches/menu_patch.cpp` checks the player's package against the
hash the EBOOT carries for it, applies the edits, writes the patched package
to an overlay folder the file system lays over the disc (`game/patch101`),
and writes the patched hash into the EBOOT's own table (the engine checks
loaded packages against it). The pages reach the port through two natives
the script already had (`GetString`, `UpdateDisplayParam`), whose exec
thunks `src/ui/settings_menu.cpp` replaces; it owns the rows, the values
and the `dod3.ini` writer. With the Spanish translation installed and
switched on, the pages' names, rows and values are given in Spanish, in
the translation's own words for the game's menus; with the game in
French (`DOD3_LANGUAGE = fr`: the title is told the console's language
is French and reads the disc's `_FRA` packages), in French, in the
game's own words (`dod3_menu_language`, `src/kernel/mods.cpp`).

A script package that is not the update's -- a mod's -- gets the functions
it left as they were (`patch_mod`, `src/patches/script_package.cpp`), if the
numbers in their bodies mean the same in it: its names, imports and exports
have to begin with the original's (a hash), and its properties and structs
to be the original's. A mod may also be made on a package this patch was
already in, so a body an earlier version of the patch made, known by its
hash, is replaced too; the new body is always made from the original one,
which such a package still holds, unused, or else from the update's own
package, which the setup keeps while the mod is on
(`game/modfiles/<mod>/orig`). A function the mod changed itself stays the
mod's; the functions are in groups, and one that is of use only whole is
left out whole. The rest of the mod's package stays byte for byte, and its
hash goes into the table -- also when nothing can go in and it plays as it
is. The table's other files (the start-up and script packages, the
two COALESCED files) get their own hash too when a mod that is on has put
one in the update's folder (`dod3_table_hash_file`): a package's is of its
contents inflated, any other file's of the file as it is.

Most rows set the engine's own switches (`src/patches/sysset.cpp`). Two act
on the game's code: Depth of Field Off zeroes the near and far blur
amounts of the post-process scene proxies (the uber composite's and the
depth-of-field/bloom effect's) as `CreateSceneProxy` makes them, so
everything stays in focus and the bloom and grading are untouched;
and Blood on Screen skips `USqex03GameHUDBlood::Draw` (the splatter) and,
for Off, zeroes the low-health border's colour after
`USqex03GameHUDDying::Update`. Both are virtuals, replaced at run time with
`ppu_register_function`; no re-lift.

## Button prompts

Every button the game draws, in its text, its menus' help bar and its HUD,
is a sprite of one layout (`HUD_COMMON.menu.icon_button`, 28 rectangles)
over one 256x128 atlas of DualShock 3 buttons
(`HUD_COMMON.Texture.icon_button`); the text reaches it through a control
code in the message tables. The cooker put the same atlas in seven
packages, so its content hash names it wherever it was loaded from.

The draw engine asks the port about each texture it uploads
(`rsx_draw_engine_set_texture_standin`), and for that atlas
`src/patches/prompts.cpp` answers with another: the same rectangles drawn
for a DualShock 4, a DualSense, an Xbox pad, a Switch pad or the keyboard
(`tools/prompt_atlas.py`, at four times the size). The rectangles reach the
GPU as normalised coordinates, so the larger atlas is only sharper; it is
handed over at the internal resolution's scale, because the game samples it
without mip levels. Which set is shown follows player 1's pad as SDL names
it, or `DOD3_PROMPTS`; a change asks the engine to put its question again,
and only the atlas is uploaded anew.

A few prompts are not sprites of that atlas, and the same hook answers for
their textures, each named by its content hash (`kTarget`):

- Words drawn into a texture: the title screen's "Press the START Button"
  (`hud_title.Texture.font_start`) and the cutscenes' "Press START to Skip"
  with the loading line under it (`HUD_BATTLE.Texture.demo_skip`, which has
  a second copy in the maps' packages), each in English and French. The
  same sentences with the button's name on the pad held (OPTIONS, MENU, +)
  are tiles of one sheet a set, `src/res/prompts/words_<set>.png`, drawn by
  `tools/prompt_words.py` from the layouts' numbers: each line keeps the
  cap height, base line and edge of the game's, and the title's line leaves
  empty the columns where `hud_title.menu.font_start` cuts it into the
  three pieces it lights one after another. The keyboard's sentences have a
  gap, and the cap of a key bound to Start is laid into it: Enter when it is
  one of them (the default is Esc, then Enter, and "Press Esc" on a title
  reads as "leave"), else the first.
- A button drawn into a picture: the Circle on the bar that calls the dragon
  (`HUD_BATTLE.Texture.d_icon`, and the tutorial's picture of it,
  `tutorial_pic57`), and the pad on the controller settings page
  (`hud_pause.Texture.icon_option_config`), whose layout lights the button
  being set at fixed places. These stay the game's pictures: the texture is
  decoded as it is uploaded, and the set's glyphs, taken out of its atlas,
  are laid over the buttons drawn into it. A DualShock 4 and a DualSense
  have those same buttons and keep the pictures.

A few lines of text name a control in words ("Press the START button to
open the Pause Menu", "Use the left stick to ..."). A line leaves its
message table through `USqex03DataMessage`'s `GetString` or
`GetMessageData`, both virtuals, so the function registry replaces them
without a re-lift, and the port hands the line on with those words changed
(`kRule`, English and French): the START button becomes the button's glyph,
by the control code the other lines use, and on the keyboard the sticks
become the glyphs of the keys and the mouse that stand for them.
`DOD3_PROMPTS_TEXT=0` leaves the text alone; `DOD3_PROMPTS_LOG=1` prints
each texture answered and each line changed.

With `DOD3_PROMPTS=ps3` nothing is answered and no line is changed: the
game's own art and text.

## Keyboard, mouse and the camera

The pad library takes port 0's state from the port as well as from a real
pad (`cellPad_set_host_input`): `src/input/kbm.cpp` turns the keys and
mouse buttons held into buttons and stick directions by a table of
bindings read from `dod3.ini`. The two are merged, and whichever was
touched last decides the button prompts; the keyboard's prompt atlas is
made at start-up from a sheet of key caps, so it shows the keys bound.

The mouse is not a stick. The script hands the pawn's native code the
camera stick as two floats (`GetCameraMoveX`, `GetCameraMoveY`); the
settings patch routes them, and the frame's time, through the port
(`src/input/camera.cpp`). Measured frame by frame with constant values in
their place, the native code turns the view left and right by 3440 x value
x dt squared degrees and up and down by about 64 x value x dt, with no
dead zone or limit. So the mouse's motion since the last frame, a turn in
degrees, divided by that is the value that makes exactly the turn: the
view follows the hand to within a percent. The pitch's rate falls away
towards the ends of its range and is read off the view's own pitch, which
the script reports each frame. The window's side is raw input and a
hidden, confined cursor while the game has the focus
(`ps3recomp/libs/video/rsx_host_mouse.c`). On macOS the Metal backend does
it for its own window (`rsx_metal_backend.m`): the cursor is hidden and
detached from the mouse, whose events still carry the motion, and the keys
and mouse buttons the bindings read are that window's record of the events
it was sent, so nothing is held unless the game is in front.

The left and right turn speed is therefore proportional to the frame time:
right at the 30 frames a second the game was made for, a quarter of that
at 120. The stick's X is scaled by (1/30)/dt above 30 frames a second, so
the camera turns as on the console at any rate. The up and down speed does
not depend on the frame rate (the native code divides the yaw's step by a
number that grows as the frame time shrinks, and not the pitch's), but the
view's pitch only stands on multiples of 4 units (0.022 degrees) and a
frame's step is rounded to them, down and up differently: at high frame
rates a slow push up stood still while the same push down ran fast. Above
30 frames a second the port keeps the pitch on the course the stick and
the mouse ask for, at the game's own up/down sensitivity, reading what
each frame made of it off the view and asking for what is owed besides
(`DOD3_CAMERA_SPEED=original` for the game's own). The dragon's camera has
not been measured and its stick is left alone.

## The 1.01 update

The port runs the game's 1.01 update, as a PS3 with the update would. The
update is the official package: a new EBOOT and a `PATCH` folder of
replaced packages. Its native code is the same compiler's build of the same
source with 452 of 30,134 functions changed (the Japanese voice DLC, French
text, fixes) and the rest moved; `tools/eboot_diff.py`, `tools/addr_map.py`
and `tools/data_map.py` found the 1.01 column of every address the port's
code knows (`src/cpu/eboot.h`). The SPU programs are byte-identical.

The update installs whole under `game/disc/game/BLES00000`, and a 1.01 build
boots the title as its update (`PS3_GAME_PATCH`): cellGame reports the
update's folder, and the engine finds every patched file there. A 1.00 build
never reads it, so one game tree serves both.

## DLC

The 20 PSN packs install as a PS3 installs them, under
`game/disc/game/NPUB31251/USRDIR`, where the disc title looks for them at
boot. Their content is plain UE3 packages; the few licence-bound files are
not read, except the Japanese voice pack's two file lists, which the port
writes itself from the installed files (`src/kernel/dlc.cpp`).

## The setup, the launcher and mods

`src/ui/wizard.cpp` is the first-run setup and `src/ui/launcher.cpp` the
launcher every later start opens (Play, Mods, DLC, Settings, Trophies): Dear ImGui
over a small platform layer (`ui/ui.h`: Win32 + Direct3D 12, Cocoa +
Metal, SDL3 on Linux and Android, or Vulkan on the console's display,
`ui/ui_console.cpp`). `src/ui/device_setup.cpp` is a second setup, for a
pad or a touch screen alone: it finds the player's files in an `install`
folder (and where the player points it) instead of asking for each, and is
the whole setup on Android and a console
([CONSOLES.md](CONSOLES.md#the-device-setup)). The desktop setup also
writes the folder a PlayStation 5 takes, the port's title with the
installed game in it (Prepare for PS5, `install/console_package.*`). Both are drawn with the same pieces (`ui/look.*`: the Inter fonts,
the colours, the game's key art from the player's own disc or package,
buttons, cards) and share the file checks and the install job
(`ui/setup_shared.*`). The launcher's Settings read and write `dod3.ini`
with `ui/ini.*`, which reads it as the game does (the first of a key set
twice counts).

On Windows the launcher also looks for a newer release as it opens
(`install/update.*`): it reads the repository's release list (not GitHub's
"latest release", which leaves pre-releases out) on a thread nothing waits
for, and offers the newest one above its own version that has a Windows zip
of its own kind (`-win64.zip`, or `-win64-NoAVX2.zip` for a NoAVX2 build)
with a SHA-256 digest. Install Update downloads the zip into `.update/`
beside the program, checks its size and digest, unpacks it, and swaps each
file in: the old one renamed to `<name>.old` (Windows lets a running
program and its loaded DLLs be renamed), the new one moved into its place;
a failed swap puts back every file swapped so far. `game/`, `gamedata/` and
an existing `dod3.ini` are never written. The launcher then starts the new
`dod3.exe` and closes; the new one's first start removes the `.old` files,
and the files an earlier release had beside `dod3.exe` that this one no
longer ships (`kObsolete` in `install/update.cpp`: exact names, in the
program's folder only, and never a DLL the program has loaded; `zlib1.dll`
is the one so far, zlib's DLL being `z.dll` since 0.7.2).
The approach follows King Kong Recompiled's updater. A Windows or Linux
release brings its default settings as `dod3.default.ini`, which the program copies to
`dod3.ini` only when there is none, so no update replaces the player's.

Another launcher can do all of this in the port's place
(`recomplauncher.json`, for RecompLauncher and Quiver Launcher):
`dod3 --prepare` is the setup with no window (`prepare_cli` in
`install/install.cpp`: the same checks and install job, progress on standard
output), and with `RECOMPLAUNCHER=1` in the environment the port's own
update check is left out.

The launcher's Trophies page (`ui/trophies.*`) reads the disc's trophy
pack (`PS3_GAME/TROPDIR/NPWR04682_00/TROPHY.TRP`, through the runtime's
`trophy_pack.h`) and the unlocks the game wrote (`gamedata/trophies`). In the
game, the runtime's `sceNpTrophy` (rewritten after RPCS3's: the firmware's
error codes, hidden trophies, the platinum through its links) keeps the
unlocks in that file and tells the port of each through `trophy_host.h`;
`src/ui/overlay.cpp` shows the pop-up through the renderer's host overlay,
in an ImGui context of its own on the presenting thread.

RecompLauncher's achievements (`src/kernel/achievements.cpp`, with the
Recomp Achievements library in `third_party/rl_achievements`) start only
when `RL_SESSION` names the launcher's pipe. The launcher holds a "native"
PS3 list (each trophy by its id, the platinum left out), so the game sends
just trophy ids: each one from the overlay's trophy listener as it is
earned, and the ones already in `gamedata/trophies` once the game has
registered its trophies (as `earlier`). It also says when the save is
loaded (a wrapper on `cellSaveDataAutoLoad2`, the one load the game makes,
at boot) and when a cheat of the Cheats tab is on (Final Song Auto-Play
included). A thread reads the launcher's messages; its
"quiet" leaves out the game's own pop-up. Built on Windows, macOS, Linux
and Android (there the launcher hands the session over as an extra of the
app's intent: [ANDROID.md](ANDROID.md#recomplauncher)); never on a console.

The Cheats tab's switches (`src/patches/cheats.cpp`), after a PS3 code list
for the Japanese release, wrap the functions those codes patched, all
reached by vtable, at run time with `ppu_register_function`: when the game
sets the player's health or blood gauge it is asked for the largest value
(the game's own clamp makes it the maximum; only for the pawn the player's
controller holds, Zero or the dragon), an item's removal takes a count of
0, and a mission timer's tick gets no time. The materials of a weapon
upgrade are not items of that kind: the shop's script counts one down in
the save data itself, so Infinite Items also wraps the script's `i--`
(a native, called through `GNatives`) and puts the one back where the
variable was a material count.

Each file the player adds is recognised by itself (`install/install.cpp`):
the disc by its PARAM.SFO and the hash of its EBOOT.BIN (`install/iso.cpp`,
an ISO 9660 reader), the update, the DLC and the PSN release's game by their
package content IDs and footer checksums (`install/pkg.cpp`), a mod the
setup knows by its packages' sizes and digests or its folder's layout (a
`.zip` through `install/zip.cpp`); any other package whose content ID is
for BLUS31197 or NPUB31251, debug or retail, is a mod too.
The game is taken only whole: the disc's folder, a disc image or the PSN
package is held against the title's own file list
(`PS3_GAME/USRDIR/SQEX03GAME/PS3TOC.TXT`, each file with its size), and an
image must be as long as its files reach; a copy with files missing or of
the wrong size is refused with the first one named (`DOD3_DISC_CHECK=0`
takes it all the same, for a test copy without its movies).
Each part is unpacked into a staging folder and moved into place whole, so
a failure leaves nothing half-installed. The game's executable is made from
the update's EBOOT.BIN (`install/self.cpp`) and checked by its hash. The
title's own first-boot copy of 5 GB of game data is laid out as links onto
the disc instead (`gamedata_layout`), at install and at every boot.

A mod leaves the player's game files as they are. Its files go to
`game/mods`, at the path each stands in for under `game/disc`, and
`src/kernel/mods.cpp` serves them from there through the file system's path
hook. Only the files for the update's own folder, which the title lists, go
into that folder, with the update's files they replace kept in
`game/modfiles/<id>/orig/`. `game/modfiles/<id>.txt` lists every file a mod
put in place, so Remove takes that mod alone out and puts the originals
back without the update package. The launcher's switch moves the listed
files to `game/modfiles/<id>/off/`, puts the originals back meanwhile and
marks the mod off (`<id>.off`); on moves them back. The DLC Undub's voices
go beside the voice pack's (`DLC_JPV/UNDUB`), and the game's own Voice
option switches them.

`mod_layout` says where a package's files go, by the title in its content
ID and each file's path, whatever its spelling (the result is upper case,
as the title asks for its files): `USRDIR/PATCH` into the update's folder;
BLUS31197's `USRDIR/FIOS-UNREALENGINE3` and NPUB31251's `USRDIR/DLC` and
`USRDIR/DLC_JPV` into `game/mods` under the folders the console has them
in; and the PSN release's own folders (NPUB31251's `USRDIR/SQEX03GAME`,
`ENGINE`, `BINARIES`) under the disc's `PS3_GAME/USRDIR`, except COOKEDPS3
and COOKEDSOUND, which the title reads through its game-data install and
which go there. The package's own top-level files are dropped; an
EBOOT.BIN, system modules, trophies, licences and files anywhere else are
left out and counted, and `game/modfiles/<id>.info` keeps that with the
package's content ID and file name for the mod's card.

A file in place belongs to one mod, so two mods with the same file are
never on together: adding one, or switching one on, is refused while a
mod that is on lists the same file (`mod_conflict`). The title's file
lists are the exception. A mod may bring a PS3TOC.TXT for the folder its
files go into -- the Spanish translation brings two, each the disc's list
with its own files' lines changed -- and on the console the last one
installed replaces the others.
Here each stays with its mod (`game/modfiles/<id>/toc/`, marked `T` in
the mod's list) and the one in place is made from them whenever the mods
that are on change (`compose_tocs`): the list of the first mod that is on
and has one, as it is, then every other such mod's files, each by the line
that mod's own list has for it or, failing that, with the file's size. An
install from before this (a mod's list among its files) is converted the
first time a mod is added, switched or removed.

## The free camera and the photo mode

The camera script, `Sqex03GameCamera.UpdateViewTarget`, works out each
view's point of view. The script patch hands that to the port at the end of
the function and, while the free camera flies (`src/input/freecam.cpp`, F5),
takes its location, rotation and field of view back before the engine fills
its camera cache. So the engine culls, lights, shadows and post-processes
from where the free camera is, on every renderer. Holding the world still is
the engine's own pause for everything but the player (`bPlayersOnly`), with
the player's pawn stopped as well.

The photo mode (`src/photomode/`, F6) is the free camera with a panel. Its
look is set on the engine's post-process scene proxies, which the engine
makes anew every frame on the game thread: `src/patches/sysset.cpp` hands
each new proxy to the photo mode before the render thread gets it, so
nothing has to be put back when the photo mode ends. The panel
(`src/ui/photomode_ui.cpp`) is drawn in the host overlay, which only the
Direct3D 12 presenter has; elsewhere F6 says so in the log and does nothing.
[FREECAM.md](FREECAM.md) and [PHOTOMODE.md](PHOTOMODE.md) have the keys and
the settings.

### Face poses

The photo mode's face expressions move Zero's face bones the way the game's
own FaceFX data says. None of that data is in the repository:
`src/photomode/facefx_reader.cpp` reads it from the player's files the
first time it is needed, in about a millisecond. It is in `PL_ALL_SF.XXX`,
whose first export is the FaceFX asset of Zero's cutscene face (the disc
and the PSN release have the same file). The reader inflates only the zlib
chunk that holds it, finds the bone list and the face graph inside FaceFX's
own data, and turns each bone's posed position and rotation into a move
from its rest pose, in the engine's axes. The top of the reader describes
the file layout. If the file is missing or not the one it knows, the reader
says why and returns nothing, and the photo mode carries on without face
poses.

`tools/facefx_check.cpp` runs the reader on a game folder without the game.
It shows where the data is and how long reading it takes, and, given a pose
table like the one in pull request #46, compares every value with it.

## Audio

MultiStream runs on the SPUs as on the console; the mixer feeds WASAPI on
Windows and SDL3's audio on macOS (CoreAudio), Linux and Android, paced one block per 5.33 ms by
the clock (pacing on buffer room mixed in bursts and lost blocks). The
sound-driver threads and the mixer task run at high priority.

## What made the difference

Measured in the chapter 1 battle on an i9-13900K / RTX 4090, from the first
Windows run at 49 fps to the game's own 120 fps ceiling at 720p:

- guest loads and stores through the page table instead of four tests per
  access (45 → 81 fps); `sys_lwmutex` as a user-mode lock word instead of a
  kernel semaphore (40 → 50); the indirect-call cache; the lifted code at
  x86-64-v3 with the registers as locals;
- SPU task threads pooled, GPU vertex buffers pooled, textures write-watched
  instead of hashed every frame (+13 fps, walker 6.5 → 4.4 ms);
- the SPU sources built with SSE4.1 and FMA (the mixer task 50% → 16% of a
  core), the mixer paced by the clock;
- the garbage collector native, parallel and deferred into the limiter's
  sleep (a 20 ms frame every 15 s → none over 20 ms); the ShaderPatching
  memo and patch loop (+22 fps uncapped); the PhysX taskset at its hardware
  contention (the destruction scene 38 → 57 fps);
- `sys_lwcond` signals that wake their waiters (loads ~10 s faster), MFC
  slots released per job, snapshots kept by copy draws at 4K (GPU busy 500
  → 220 ms/s).

The lifted code itself, later (i9-13900K, uncapped at 720p, each scene
run in turn with the build before): the hub 187 → 205 fps, its main thread
2.05 → 1.40 ms of CPU a frame and the render thread 2.67 → 2.04; the
chapter 1 battle 179 → 208 fps, main thread 4.6 → 2.9 ms, render thread
3.6 → 2.3; from the start to the title 9.3 → 8.2 s; the executable 430 →
293 MB. What did it: registers written back only where changed and read,
the CR fields as locals, no thread-local guards, one page test for a run of
accesses, SSE forms of the AltiVec loops.

A sweep of every part of the game (the 100% save, each part loaded from
the book and played for two minutes) found the slowest ones -- 77 to 105 fps
against the 120 cap -- held up in one place: the walker waiting 2-5 ms a
frame at the fence after the occlusion queries, for a frame of GPU work it
had handed over only at that fence. Handing it over every 256 records
instead, paired in one run: one of them 95 → 109 fps (91 → 107 at 4K), the
heaviest 77 → 89, a part at the cap unchanged. The present's pacing had to count presents
rather than submits for it (a fence two submits back was this frame's own).
Skipping the sync altogether reaches the cap there but flickers; holding the
fence back while the walker goes on gains nothing, because the game waits
for those counts before its next queries.

Measured as no gain, so nobody repeats them: pinning to the P-cores, EcoQoS
opt-out, parallel job-chain workers
(`SPURS_JC_PAR`: the jobs are too small), vsync off at a cap, the five-test
inline store path, `-O3` on the lifted units (byte-identical objects),
profile-guided optimisation of the lifted units (`DOD3_PGO`, an IR profile
of a battle run and an idle run: the idle scene 8% slower, the collision
test 10% more cycles per call -- the layout the profile asks for does the
huge units no good).
