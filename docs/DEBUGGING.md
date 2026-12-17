# Debugging and measuring

Everything here is an environment variable (or a `dod3.ini` key, same
names) and a line in the log. The game writes `dod3.log` beside the
executable when it has no console; the previous run is `dod3.prev.log`.
On a Mac both are in the app's data folder; on Android in the app's folder
on the shared storage, and the switches go into `dod3.env`
([ANDROID.md](ANDROID.md)); on a console in the title's data folder, the
run before as `dod3.before.log` ([CONSOLES.md](CONSOLES.md)).

## A player's log

What a report's `dod3.log` says without any switch, in the order it comes
(`python tools/log_summary.py dod3.log` prints all of it on one screen):

| Lines | What they say |
|---|---|
| `=== Drakengard 3 Recompiled <version> ...` | the release |
| `[system]` | the system and its version (Wine or Proton when the Windows download runs under them), the processor, its threads and AVX2, which download (AVX2 or NoAVX2), the memory and how much was free |
| `[settings] n from <file>`, then `[settings]   KEY = value` | every setting the file gave, and any the environment overrode |
| `[rsx engine/d3d12] adapter`, `[rsx engine/vulkan] device` and `driver` | the GPU, its driver version and memory |
| `[RSX vulkan]`, `[RSX d3d12]`, `[rsx] <renderer> renderer up` | the renderer, the window and the internal resolution |
| `[shaders] n pipelines known` | the size of the release's table of shipped pipelines |
| `[level] <map> at <n> s` | each map package the game opens, at the `[frametime]` clock |
| `[frametime] t=<n>s ...` | every 5 s: frames per second, the mean and worst frame, frames over 34 ms, and the window's pipelines (first drawn, how many the release lacked, the time spent making them and opaque draws' waits) |
| `[pipe-slow]`, `[pipe-wait]` | a pipeline that took 20 ms or more to make, an opaque draw that waited as long for one |
| `[shaders] new pipeline <n>: P ...` | a pipeline the release's caches lack, its guest-list line ([TECHNICAL.md](TECHNICAL.md), the shipped cache) |
| `[session]` | at Quit Game or the window's close: the run's length, average fps, the slowest 1 %, the worst frame, frames over 34 and 25 ms, pipelines first drawn and made |
| `[crash]` | an exception's code, address, the host and guest functions and the stack (Windows) |

A stutter that the `[frametime]` line shows with pipelines first drawn and
waits is shaders being made: the release's list lacks them when the
`[shaders] new pipeline` lines name them, and `tools/shader_cache.py new`
adds those lines to the guest list (a line whose program the list does not
hold needs the player's `cache/dxbc/guest_programs.bin`). A stutter with no
pipelines in its window is something else: `DOD3_SLOW_FRAME_MS`,
`RSX_HITCH_LOG` and the profiler below.

## Hands-off runs

- `tools/live_bench.sh <tag> <seconds> [VAR=val ...]`: a run of the chapter 1
  battle with nobody at the controls (`tools/autoplay.sh` starts a new game,
  skips the cutscenes until the battle HUD is on screen, then fights), and
  a summary of its frame times (`tools/bench_summary.py`). Frame rates from
  a run a person played in are not comparable. Run-to-run variance is 5-15%,
  so compare pairs, or use `DOD3_AB`. `AUTOPLAY_CUTSCENE=1` instead skips
  the chapter's opening movie and presses nothing more: the game idles at
  its starting spot while the area streams in, then stands still, the same
  every run (`FROM=120` for the steady part); the closest thing to a
  deterministic benchmark of the main thread, for comparing two builds of
  the lifted code. The hooked collision test's cycles per call
  (`DOD3_HOT_LOG=1`) is the other low-noise signal for such changes.
- `PAD_NO_HOST=1` (`tools/live_bench.sh` sets it): no controller and no key
  of the host's reaches the game. Controllers are read whether or not the
  game's window is in front, so one lying on the desk, or in use for
  something else, steers a run that was meant to be hands-off: a menu
  cursor a step off its place is a different run. `PAD_NO_HOST=pads`
  leaves out the controllers alone: the port's keyboard and mouse still
  come in, for a run that drives them through `DOD3_KBM_FILE` and
  `DOD3_MOUSE_FILE`.
- `DOD3_AB=<switch>[,<seconds>]`: an A/B test inside one run. It flips one
  run-time switch every few seconds, counts the frames in each window and
  reports the paired difference with its standard error, and (Windows) each
  thread's CPU time per frame in either state, with the pairs' difference and
  its error. On a busy machine windows of one second (`<switch>,1`) give a
  third of the error of four. Switches: `stores`, `icall`,
  `labelwake`, `querysync`, `jcpar`, `bufpool`, `kickbusy`, `msdsp`,
  `texwatch`, `patchhook`, `lzfmemo`, `vcwatch`, `regions` (the SPU
  functions compiled whole, `PS3_SPU_REGIONS`), `snapincr`, `aniso`,
  `collnative`, `fifofast` (the walker's bulk constant/program uploads),
  `engslow` (the draw engine's old per-draw paths; on means slow),
  `usleepspin`, `pumpsleep`, `kickhr`, `hleindex`, `fifopackets` (the
  walker's plain packets handed to the draw engine whole), `mstwin`
  (Direct3D 12: the MSAA twins), `encthread` (Direct3D 12: command lists
  encoded on a thread of their own, `RSX_ENCODE_THREAD`), `rsdepth`
  (Direct3D 12 with `RSX_RESHADE` on: the depth target ReShade is given,
  and the copy of the scene's depth kept for it), `crtfma3`
  (Windows: the C runtime's `fma()` with the FMA3 instruction; off is what a
  processor without it runs in a NoAVX2 build), `texreads`
  (only the texture units a fragment program samples bound), `earlysubmit`
  (the frame to the GPU every `RSX_SUBMIT_EVERY` records; on Linux's Vulkan
  engine every `RSX_VK_SUBMIT_EVERY`), `slack` (Linux: every thread's timer
  slack 1 ns against the kernel's 50 us), `rtidle` (the render thread's idle
  poll backed off to `DOD3_RT_IDLE_US`), `qos` (macOS: the guest's main
  thread and RenderingThreads at user-interactive QoS, whose timed sleeps
  end at most 1 ms late, against the QoS they started with, up to 5 ms),
  `lwmword` (Linux and macOS: sys_lwmutex waits on the lock word, queueing
  after 1 ms, against the queue alone, `LWM_KERNEL=1`),
  `encfilter` (Metal: a draw sets only the encoder state that changed, not
  all of it; `RSX_METAL_STATE_FILTER=0` turns it off), `vstrim` (Metal
  and Vulkan: a draw's vertex constants staged only as the rows its program
  names, and the tail; `RSX_VS_CB_TRIM=0` stages all 512 rows),
  `decomp` (a build with native
  bodies: those `DOD3_DECOMP_AB=<name>[,...]` names, or all, native or
  lifted; [below](#the-native-paths-and-their-checks)), `none` (the
  control, which must report no difference). `DOD3_AB_FROM=<s>` skips the boot and menus
  (default 70).
- `tools/replay_regress.sh`: the rendering regression. Replays RSX captures
  through the engine headlessly and compares the frames with a reference set
  (`tools/compare_frames.py`). The captures and references are made from the
  game and are not in the repository: record captures with `RSX_CAPTURE`
  (`tools/capture_run.bat` + `tools/capture_now.bat` capture 30 frames at a
  problem the player reaches), and keep a known-good replay as the
  reference. Each renderer wants its own reference: Metal and Direct3D 12
  frames differ by a few levels of rounding.
- `rsx_replay <capture> --bench <n>`: the walker's benchmark. The capture
  is decompressed into memory and played n times in one process, the first
  pass warming the caches; each pass prints the engine's CPU per present
  (wall time, thread CPU, and the replay's own page copies taken out). The
  same every run, so two builds compare without a game (alternate them a
  few times; the machine's load still moves it a few percent). In the bench
  the replay stands in for the game's write-watch, from the capture's page
  records; `RSX_REPLAY_WATCH=0/1` overrides. `RSX_REPLAY_PROF=1` (Windows)
  samples the replay thread and prints its hottest functions, self and
  inclusive; `RSX_REPLAY_PROF_CALLERS=<function>` who calls one,
  `RSX_REPLAY_PROF_LINES=<function>` its own samples by source line.
  `--fifo` plays the capture through the real FIFO walker, and
  `RSX_REPLAY_AB=1` with `--bench` runs every other pass without the
  walker's whole packets (`ps3recomp/runtime/host/rsx_replay.c` lists the
  rest).
- `rsx_replay <capture> --out <prefix> --from <present> --hold <present> <n>`:
  that present's frame played n more times, each written
  (`<prefix>.<present>.h<k>.ppm`): a scene that stands still. What changes
  from one held frame to the next is the renderer's own doing, which is how
  to look at a temporal upscaler (`RSX_UPSCALE`, with `RSX_VIEW_CONSTANTS=0,5`
  for this game): its sub-pixel offsets, and what it makes of them. Without
  an upscaler the held frames are byte-identical.

## Frames

- `PS3RECOMP_FRAME_GRAB=<prefix>`: creating `<prefix>.req` makes the game
  write the next presented frame to `<prefix>.ppm` (what autoplay's HUD check
  and the installer's test hook use). A request file that holds a number n
  asks for the next n presents in a row, `<prefix>.000.ppm` on (Direct3D
  12; each grab waits for the GPU, so the game's clock runs on between
  them). `PS3RECOMP_FRAME_DUMP=<path>` with
  `_EVERY` and `_SEQ` dumps frames on a schedule; `RSX_DUMP_FULL=1` at the
  internal resolution. `tools/ppm2png.py` converts a frame.
- `PS3RECOMP_METAL_WINDOW_GRAB=<prefix>` (macOS): the same request file,
  for what the window shows: the window's size in pixels, the bars, and where
  the frame sits in it (the Aspect Ratio setting's placement).
- `RSX_FRAMETIME=0` turns off the `[frametime]` line every 5 s (fps, mean and
  worst frame, frames over 34 ms).
- `RSX_PRESENT_PACE_LOG=1`: with a frame-rate cap the renderer holds each
  finished frame for a moment so that the presents are evenly spaced
  (`rsx_present_pace.h`), and this says every 2 s how even: the spread of
  the frames' arrivals and of their presents, the share of each more than
  15% off the one before, the wait, and the frames that came too late for
  it. `=2` a line per frame. `RSX_PRESENT_PACE=0` turns the pacing off.
- `DOD3_FPS_ADAPT_LOG=1`: the cap `DOD3_FPS=adaptive` has chosen, every 2 s,
  and the frame time it chose it from. `DOD3_FPS_ADAPT=<quantile>,<margin>,
  <seconds>` (0.95,1.04,1.5) tunes it: the share of the frames that must be
  made in time, the spare time asked of them, and the stretch looked at.
- `RSX_SCALE_MIN=<pixels>`: render targets under that size either way keep
  the game's own size at any `RSX_SCALE` (200 here: the 322x182 blur chains
  of the light shafts and the bloom, which show their taps when scaled).
- `RSX_HITCH_LOG=<ms>` lists frames over that, with the walker's GPU-blocked
  time and what it uploaded in the frame (textures: creating, decoding and
  staging them; vertex buffers; pipelines); with `DOD3_PROF` also the
  sampled stacks of the frame;
  `DOD3_TRACE_HITCH=1` adds the events of the frame before it (guest sleeps,
  drains, label writes, flips, ring recycles) as `[trace]` lines.
- `DOD3_FRAME_CPU=<ms>` (Windows): for each frame longer than that, the
  threads that used the CPU during it, from thread cycle counters.
- `DOD3_STUTTER_MS=<n>`: per slow frame, `[stutter-rsx]` (textures, vertex
  conversions, pipelines built), `[stutter]` (guest threads) and, on macOS,
  `[stutter-cpu]`.
- `RSX_GPU_TIME=1` (D3D12): GPU time per submit and the draw/barrier/PSO
  counts; `=2` the costliest passes. `RSX_DRAW_STATS=1`, `RSX_SNAP_STATS=1`
  (snapshots), `RSX_SYNC_STATS=1` (the walker's GPU waits), `RSX_PIPE_LOG=1`
  (pipelines built), `RSX_SURF_DUMP_DIR=<dir>` (every surface).
- `RSX_PASS_LABELS=1` (Metal): every encoder the engine makes is labelled
  with its pass number, target size and format, draws and load actions,
  so a GPU trace names the passes: `xcrun xctrace record --template 'Metal
  System Trace' --instrument 'Metal GPU Counters' --launch -- <rsx_replay or
  dod3> ...`, read with `xctrace export`. The counters give the limiters
  (ALU, texture sampling, bandwidth and so on). `RSX_PASS_SPLIT=1` with it
  puts each draw of a single-sampled pass in an encoder of its own,
  labelled with its shaders' HLSL hashes (the MSL cache's names), to time
  draws one by one. It is for profiling only: each encoder reloads what the
  one before stored, and occlusion counts cover one draw at a time.
- `RSX_HDR_DEBUG=1` (with `RSX_HDR=1`): the HDR plane shown within SDR's
  range: the frame dimmed where the plane has nothing, purple where
  something was drawn over the composite's picture (the HUD should be
  purple), and bands by how bright a pixel is: blue, green, yellow and
  orange above 1, 2, 4 and 8 times white, red near the display's peak.
  Window captures of an HDR
  window come out clipped; this view survives them. `RSX_HDR_GAMMA=srgb`
  decodes the frame with the sRGB curve instead of a 2.2 power. On a Mac,
  `PS3RECOMP_METAL_WINDOW_GRAB` of an HDR window also writes the values to
  `<prefix>.pfm` and the brightest pixel and the share above white to the
  log; the log's `HDR: headroom` lines say when macOS takes the headroom
  back (a covered window).
- `PS3RECOMP_FRAME_HOST=1`: frame grabs at the internal resolution instead
  of 1280x720.
- Upscaling and frame generation (Direct3D 12, and macOS's MetalFX;
  `RSX_UPSCALE`, `RSX_UPSCALE_QUALITY` and `RSX_FRAMEGEN` are in
  [PLAYING.md](PLAYING.md#settings)): `RSX_TEMPORAL_SHOW=motion` shows the
  motion the upscalers are given (on a Mac grey at none and full colour at
  `RSX_TEMPORAL_SHOW_PX` scene pixels, 8; `=depth` the depth MetalFX is
  given), `RSX_TEMPORAL_LOG=<present>` prints 40 frames' numbers from that
  present on (on a Mac also how many draws had their own motion drawn),
  `RSX_JITTER=0` leaves the sub-pixel offsets out, `RSX_OBJECT_MOTION=0`
  the surfaces' own motion (the camera's alone is left), `RSX_MIP_BIAS=<n>`
  sets the textures' LOD bias by hand.
  Sharpening: `RSX_UPSCALE_SHARPNESS` (0 to 1, default 0.3) after a vendor's
  upscaler, `RSX_TAA_SHARPNESS` (0 to 1, default 0.5) after the renderer's
  own, `RSX_FSR_SHARPNESS` for FSR 1.0 (stops of less sharpening, 0 the
  most, default 0.25). `RSX_JITTER_LOG=<frame>` lists, for three frames from
  that one, the draws that took the sub-pixel offset by target, clip and
  viewport; `RSX_DEPTH_NOTE_LOG=<present>` says, from that present on, which
  depth target the engine takes for the scene's and when it keeps a copy of
  it for the upscaler. `RSX_FRAMEGEN_DEBUG=1` draws the frame generation
  library's tear lines and reset marks; `RSX_FRAMEGEN_LOG=1` prints, for
  every frame, whether a frame is generated before it, and its resets;
  `RSX_FRAMEGEN_DUMP=<prefix>` writes, while the file `<prefix>.on` exists,
  each frame three times over: as presented (`.real.ppm`), without the
  game's interface (`.hud.ppm`, what the library moves) and the frame the
  library made to show before it (`.gen.ppm`). A frame grab never shows a
  generated frame, and a picture of the window only whichever frame was on
  screen. `RSX_FRAMEGEN_COVER=0` hands the library the scene under a loading
  screen or a fade, as the first releases with frame generation did
  (TECHNICAL.md, frame generation). The log's `[upscaler]` lines name the
  library in use, with its version and sizes, and say why one was refused.
  The Vulkan renderer (Linux, Android, the consoles, `RSX_BACKEND=vulkan`)
  takes the same `RSX_TEMPORAL_SHOW=motion`, `RSX_TEMPORAL_LOG`,
  `RSX_JITTER`, `RSX_MIP_BIAS`, `RSX_OBJECT_MOTION` and sharpening
  switches; its FSR 3.1 has `RSX_FSR3_DEBUG=1` (the SDK's checks of what it
  is given, in the log), `RSX_FSR3_VIEW=1` (FSR's own debug view),
  `RSX_FSR3_WAVE=0|1` and `RSX_FSR3_FP16=0`; its log's `fsr3:` lines say
  the context's sizes and memory, and why FSR stopped.
- `DOD3_PERF_OVERLAY=fps|full`: the frame-rate read-out players have
  (PLAYING.md), drawn by the host overlay (`src/ui/overlay.cpp`).
- `DOD3_VULKAN_LAYER=0`: over the Vulkan engine (Linux, Android, the
  consoles) the host overlay draws the shader bar alone and goes when the
  bar is over (`src/ui/overlay_vulkan.cpp`). Unset, it draws the trophy
  pop-ups, the game's message dialogs and the read-out too, as over Direct3D
  12 and Metal. Windows' Vulkan renderer always has the whole layer.
- `DOD3_SHADER_BAR=0`: no "Preparing shaders" bar (`src/ui/warmup_bar.cpp`,
  over the toolkit's `rsx_warmup.h`). Its `[shaders]` lines say when it
  came, how far the build had got, and when it ended or Esc skipped it; the
  engine's `pipeline list:` lines give the warm-up's own time and, after a
  skip, where it stopped; `DOD3_SHADER_BAR_LOG=1` adds a line a frame (its
  phase and fade) from the warm-up's first sighting until the bar is over.
- `DOD3_SHADER_WAIT=0`: the game starts at once and the warm-up runs beside
  it, as before 0.8.6 (unset, the game waits for it: `[shaders] the game
  waits for its shaders` and `[shaders] ready after <s>: <n> of <m> built`;
  `=mission` starts at once too, and a level's map open waits:
  `[shaders] a level waits for its shaders`. A long wait on every start, not
  only the first after an update, means the driver's or the engine's pipeline
  cache is not kept: the `pipeline cache:` lines say whether it was read and
  saved).
  `DOD3_KBM_FILE=<path>` presses keys through a
  file without the window's focus, for tests (`src/input/kbm.cpp`): a line
  such as `Esc #10` holds Esc for ten pad polls; the file is emptied when
  read. The pad's host input has to be on for it (no `PAD_NO_HOST`, or
  `PAD_NO_HOST=pads`).
- `RSX_FP_OVERRIDE_DIR=<dir>`: fragment programs drawn from `<dir>/<fp-struct>.hlsl`
  where such a file exists (the game sets it to `shaders/override` when
  Post-Processing Quality is High or HDR is on at start);
  `RSX_FP_OVERRIDE_DEFINES=NAME[,NAME]` puts `#define NAME 1` above each
  file. `RSX_PIPE_LOG=1` names each pipeline's fp-struct and the dump
  (`PS3RECOMP_SHADER_DUMP`) of its translation, which
  `tools/make_postfx_override.py <translation.hlsl>` turns into the
  composite's override again.
- `DOD3_CHEAT_LOG=1`: what each cheat's wrapped call was asked for and
  what it came to (`src/patches/cheats.cpp`): every gauge change, the
  player's marked, each item removal, each upgrade material put back and
  the time limit's tick.
- `PS3_TROPHY_PREVIEW=<id>[,<id>]`: those trophies' pop-ups at boot, nothing
  recorded (with `PS3_GAMEDATA_ROOT` at an empty folder, your own unlocks
  are not read either). `RSX_OVERLAY=0` turns the host overlay off.
- The game's message dialogs (`src/ui/overlay.cpp`) are logged as
  `[msgdialog]` lines everywhere and drawn in the host overlay, which only
  Direct3D 12 has. Where it does not draw one that stays (Vulkan, or no
  frame yet), the system's message box shows it after three seconds, on
  Windows, Linux and Android; on macOS and the consoles the log alone has
  it. `DOD3_MSGDIALOG_BOX=0` leaves the box out (a test's, which must not
  take the focus). A test disc without its movies (`DOD3_DISC_CHECK=0`)
  brings up the game's own: its disc read error.
- `DOD3_RL_ACH_PREVIEW=1`: with `RL_SESSION` set (RecompLauncher's pipe),
  the `PS3_TROPHY_PREVIEW` trophies are also sent to it as earned, to test
  the channel (`src/kernel/achievements.cpp`). The log's `[achievements]`
  lines say what was sent. Without it a preview is never sent.
- `D3D12_DBG=1` the Direct3D debug layer, its errors and warnings on stderr
  (the first three of each kind; `D3D12_DBG_LIMIT=<n>` for more); `=2`
  GPU-based validation as well (slow); `RSX_VK_VALIDATION=1` the Vulkan
  validation layer.
- `RSX_VK_NO_BC=1` (Vulkan): BC textures decoded on the CPU into RGBA8, as on
  a GPU without BC compression (Mali), on any GPU.
- `RSX_D3D12_WARP=1`: Direct3D 12 on WARP, Windows' software adapter (the
  replay tool at 1 to 2 frames a second): a second opinion on a picture
  that only one vendor's driver gets wrong. It follows the API to the
  letter; captures of fire and smoke came out as they do on NVIDIA.

## ReShade

`RSX_RESHADE` (PLAYING.md, ReShade) is on by itself when ReShade is loaded
(`ReShade mode on (RSX_RESHADE=auto, ReShade loaded as dxgi.dll)` in the
log); `RSX_RESHADE=1` turns it on without ReShade, to test the game's side
alone. Its switches (Direct3D 12):

- `RSX_RESHADE_DUMP=<prefix>`: while the file `<prefix>.req` exists, the next
  present writes the depth target ReShade is given (`<prefix>.depth.pfm`,
  32-bit float, the window's size) and the back buffer as ReShade gets it
  (`<prefix>.window.ppm`, SDR only), then removes the request. In the PFM
  the scene is above 0 (1 is the nearest), the bars and a frame without the
  scene are 0.
- `RSX_PRESENT_ORDER_LOG=1`: every 600 presents, how many submits waited for
  the present before them, and (mode off) how many went to the queue while
  it was still to be made. Presents go to a thread of their own only while
  the pacing is on (a frame-rate cap, or `RSX_PRESENT_PACE=1`).
- `RSX_DEPTH_NOTE_LOG=<present>`: from that present on, also a
  `[reshade-depth]` line a frame: the vertices the frame drew, the depth
  draw's count, and the draws in the kept copy of the scene's depth (0: the
  frame had no scene).
- `RSX_RESHADE_DEPTH_WEIGHT=0` draws the depth target's strip alone,
  without the two draws of points that give it the frame's vertex count
  (ReShade then picks the game's own depth buffer whenever that one is
  about the window's size and shape);
  `RSX_RESHADE_DEPTH_REVERSED=0` writes the depth as the game has it, 0
  near and 1 far (`RESHADE_DEPTH_INPUT_IS_REVERSED=0` then).

### Checking it with ReShade

On Windows, with the renderer on Direct3D 12 and frame generation either
way:

1. Install ReShade for `dod3.exe` (setup: Microsoft DirectX 10/11/12) with
   its standard effects, and an ambient occlusion effect (MXAO from the
   qUINT package, or any other).
2. Start a new game and play to the first fight (or load a save in an open
   area). The log has the `ReShade mode on` line, and
   `ReShade: depth target <window size> (D32_FLOAT)`.
3. Home > Add-ons > Generic Depth: the list holds the game's depth buffers
   (D32S8 at the internal resolution: 1280x720 times the Resolution) and
   one D32 at the window's size whose vertex count is the largest; that one
   is ticked.
4. Turn on DisplayDepth (Home tab). Expected, with the depth input
   definitions as the setup writes them (reversed 1, upside down 0,
   logarithmic 0): the right half is the depth map, the whole scene from
   Zero to the horizon, near dark and far light, lined up with the picture
   (its "Blend Depth map into the image" option shows the outlines over
   it); the left half the normals, smooth, the ground greenish. Black bars,
   where the window is not the picture's shape, are white (far), and so
   are movies and loading screens; the title screen shows the depth of the
   scene it draws behind its menu.
5. Again at another window shape (a 1280x960 window: bars above and
   below) and at a Resolution other than the window's (Resolution 2 in a
   1280x720 window): the same, lined up.
6. With `RSX_RESHADE = 0` in dod3.ini, DisplayDepth shows what ReShade
   finds without the game's help: at a Resolution about the window's, the
   game's own depth buffer, which at the present holds only what was drawn
   after the game cleared it partway through the frame, and runs the other
   way (0 near): with the depth input above, nearly all black; at other
   sizes no depth at all. (ReShade 6.8.0, at 1280x720: the depth map
   blended into the picture was black all over until the game's target
   won ReShade's pick.)
7. Turn DisplayDepth off and MXAO on: soft shading where walls meet the
   ground, under Zero's feet, between rocks and under the enemies, which
   stays put as the camera turns; none on the sky or in the bars. Its
   debug view (AO/IL channel) shows the same in black and white.
8. Frame rate: the depth target and the kept copy cost nothing we could
   measure (the first fight at 1280x720, uncapped, on an RTX 4090: about
   200 to 230 fps with the mode off, unset and forced on, within the
   runs' own spread); with a frame-rate cap, presenting each frame before
   the next one starts may cost a few frames a second where the game has
   little to spare. ReShade's own effects cost what they cost.

## Profiling

- `DOD3_PROF=<ms>` (Windows, `src/os/win32/prof.cpp`; macOS,
  `src/os/macos/prof_mac.cpp`): an in-process sampling profiler. Every
  `DOD3_PROF_REPORT` seconds (5), each busy thread's CPU share, its hottest
  functions and where it waits; lifted PPU code is named through the function
  table (`ppu:<address>`), the rest through the PDB on Windows and the
  executable's own symbol table on macOS.
  `DOD3_PROF_TREE=<part of a thread name>` adds inclusive time over a deep
  stack and the call chains behind the waits for the threads it matches
  (`tid` matches the unnamed ones: the game's main thread and the RSX
  walker); `DOD3_PROF_CALLERS=<function>` who calls a function;
  `DOD3_PROF_FOLDED=<file>` (Windows, with `DOD3_PROF_TREE`) appends the
  matched threads' whole stacks to a file, a window per report.
- `DOD3_LOAD_LOG=1`: a timeline of the loads (`src/patches/load_idle.cpp`):
  the steps of the start-up, timed from the process's launch; when packages
  became pending and when the last was done, with the frames between, the
  longest of them, and how many of the loader's reads took the native path
  (`DOD3_ARCHIVE_NATIVE`); and every frame over 100 ms, a blocking load's. `DOD3_SLOW_FRAME_MS=<n>`
  reports frames over n ms instead (a hitch in play is 35-90 ms). With
  `DOD3_PROF` and `DOD3_PROF_TREE` each such frame gets `[slow-frame]` lines,
  what the matched threads did in it, and on macOS each load is a report
  window of its own.
- `DOD3_STALL_MS=<n>`: when no frame has been presented for n ms, every
  thread's stack, at most `DOD3_STALL_MAX` times (12), into
  `DOD3_STALL_SAMPLE=<dir>` or the log. On macOS the same switch runs
  `sample`; `tools/stack_summary.py` condenses its output.
- `PPU_WAITPROF=1`: time in syscalls by thread and guest call site, every
  5 s, with the fence poll's statistics; `=2` adds the most frequent calls
  (who sends or signals how often: which thread answers a wait).
  `DOD3_USLEEP_SITES=1` with it: guest sleeps by caller (the return address
  into whoever called appSleep and friends) and thread, the top eight every
  5 s -- which loop a polling thread is in, where the site above only names
  the function making the syscall (0x000B4464 is the rendering thread's wait
  on the empty render-command ring, 0x008B0D18 its fence poll).
- Linux: `perf` (SteamOS ships it) profiles the running game with no special
  build: the executable keeps its symbols, PPU threads carry the guest's
  names and SPU task threads `spu task` (`spu img <n>` with
  `SPU_TASK_NAMES=1`), and `perf record --sample-cpu
  --switch-events -p <pid> -- sleep 15` gives each thread's on-CPU intervals
  (the gaps in a hand-off chain) at `perf_event_paranoid` 2. The process is
  `dod3`: the walker runs on the main thread there and keeps its name.
- `PS3_TIME_LOG=1`: the date and the time zone the game was told, once
  each (the first `sys_time_get_current_time` and `sys_time_get_timezone`);
  the game stamps its saves with them.
- `PPU_THREAD_SLOTS=<n>`: the thread table's first n slots only (it has 64).
  The game makes threads all through a session, two for the physics of
  every level and one for each save, load and movie, and a slot that does
  not come back stops it at the next level; a run that completes on 24
  shows that they all do. Every `sys_ppu_thread_create` line carries its
  `tid`, and a full table says so.
- `DOD3_HOT_LOG=1`: calls per second and cycles per call of the hooked hot
  functions (the collision test).
- `DOD3_GC_LOG=1` times every garbage collection over 1 ms (`=2` adds the
  sampled stacks); `DOD3_GC_STATS=1` the cycles in the two per-object virtual
  calls.
- `SPU_TASK_STATS=1`: per SPU task image, tasks a second and their pickup,
  load, turnaround and run times. `FS_READ_TIME=1`: every file read's time.
- A crash prints the exception and a symbolised stack (`[crash]` lines);
  `DOD3_NO_CRASH_HANDLER=1` leaves it to the system.

## Audio

`AUDIO_GAPS=1` counts audio blocks the game wrote late; `AUDIO_RATE=1` the
gaps per 5 s window; `AUDIO_WRITEPOS=1` histograms where the game writes
relative to the read index.

## The native paths and their checks

| Switch | |
|---|---|
| `DOD3_GC_NATIVE=0 / 1 / check` | the lifted reachability pass, the native one (default), or both compared |
| `DOD3_COLLISION_NATIVE=0 / 1 / check` | the lifted collision test, the native one (default; `src/patches/collision_native.cpp`, generated from the lifted body by `tools/lift_native.py`), or both on every call with the nine words they write and the result compared (the first differences printed, a count every 100,000 calls; a call that differs is run through the lifted one again, and the count says how many differences that second run does not show, which are the rerun's and not the native code's) |
| `DOD3_GC_PAR=<n>` | worker threads for the collector's mark phase (8; 0 serial); `DOD3_GC_DEFER=0` collects where the game asks instead of in the limiter's sleep; `DOD3_GC_PREFETCH=0` |
| `DOD3_SPU_NATIVE=0` | the SPU hooks off; `DOD3_SPU_NATIVE_CHECK=1` runs each hooked stretch twice and compares every register and the local store |
| `PS3_SPU_REGIONS=0` | the physics tasks' compiled form off (`spu/*/spu_regions.c`, [BUILDING.md](BUILDING.md)): the lifted SPU code runs, as on a processor without AVX2 and FMA and in a NoAVX2 build. On Apple's arm64 and the Switch the compiled form is NEON (`spu_region_neon.h`). `ps3recomp/tools/test_spu_regions.py` compares the two forms on made-up inputs, on either |
| `DOD3_DECOMP=native / lifted / check / time / record` | a build with native bodies (`-DDOD3_DECOMP=ON`: the [dod3-decomp](https://github.com/soyjxck/dod3-decomp) repository in the `decomp/` submodule, [BUILDING.md](BUILDING.md); `src/cpu/decomp.cpp`): the native bodies (default), the lifted ones, both compared on every call (the two over one picture of guest memory, a block's bytes as they were when either first read it; a difference on a picture that guest memory has moved away from meanwhile is tried again, up to four times, and counted as `unsettled`, not as a difference, if memory moved under every try: other threads run on during a check, and the copies do not wait for the guest's locks), the cycles of either, or calls recorded for a replay. `<name>=<what>,...` for some functions only; the items apply in order and a bare mode is every function's, so `check,ScriptProcessEvent=native` checks all but one. (Checking ScriptProcessEvent and ScriptFinalFunction together with the script VM's bodies shows differences in scratch memory, words the lifted copies leave in a fresh heap block that the native VM keeps on the stack: the check's, not the bodies'; leave one of the two native in a run that checks all.) `DOD3_DECOMP_EVERY=<n>` checks one call in n, `DOD3_DECOMP_FROM=<s>` starts after s seconds, `DOD3_DECOMP_SHOW=<n>` prints the first n differing calls of each function (12); `DOD3_DECOMP_TABLE=<file>` names the table a checking run writes every 5 s (`decomp_table.tsv` in the working folder; `0`: none): per function with a native body the calls, the calls compared, differing, unsettled and given up, and the first of each; `DOD3_DECOMP_REC=<file>` is the file a recording run writes the calls to, `DOD3_DECOMP_REC_MAX=<n>` the calls kept a function (1500); `DOD3_AB=decomp` switches between native and lifted in one run, for the functions `DOD3_DECOMP_AB=<name>[,...]` names or else all. The releases are built with these bodies (0.7.3: 250 functions), so these switches work in a release too |
| `DOD3_SPU_PATCH_HOOK=0`, `DOD3_LZF_MEMO=0` (`DOD3_LZF_MEMO_LOG=1`) | one path at a time |
| `DOD3_MSDSP_NATIVE=0`; `DOD3_MSDSP_BIQUAD=0`, `DOD3_MSDSP_REVERB=0`, `DOD3_MSDSP_LATE=0`, `DOD3_MSDSP_FIR3=0`, `DOD3_MSDSP_RING8=0` | MultiStream's DSP plugin loops lifted (`src/apu/msdsp_hooks.c`): all of them, or the biquads, the reverb's combs, the late reverb's diffuser, the three-tap filter, the eight-tap filter on a ring alone. `DOD3_MSDSP_FAST=1` runs the biquads in plain C floats, as up to 0.8.0: faster, a few bits off the console's rounding (the default on the Switch) |
| `DOD3_MP3_NATIVE=0` | the original SPU MP3 decoder instead of ours, for comparison; `DOD3_MP3_CHECK=1` runs both. Not in a release: both need an SPU lift made with `DOD3_FW_MP3=1` (`tools/lift_spu.sh`) and the firmware's `dev_flash` in `fw/dev_flash`, and the packaging scripts refuse such a build |
| `DOD3_ZLIB_NATIVE=0` | the SPU zlib task instead of the native inflate |
| `DOD3_ARCHIVE_NATIVE=0` | the package loader's reads lifted: `FArchiveAsync::Serialize`, `FLinkerLoad::Serialize` and its `operator<<(FName&)` (`src/patches/archive_native.cpp`) |
| `DOD3_MENU_PATCH=0` | the game's own Settings menu, unpatched |

## Runtime fallbacks

Each turns a change back off, to bisect a regression: `PPU_SLOW_STORES=1`
(the old store path), `PPU_ICALL_SLOW=1` (no indirect-call cache),
`LWM_KERNEL=1` (lwmutex waits on the kernel queue alone: on Linux, not on the lock word first), `PS3_LWCOND_SLEEP=1`, `PS3_LWCOND_POLL_MS=1` (an lwcond wait gives up after 1 ms, as before; default 50), `GCM_POS_FLIP=0`,
`RSX_TEX_WATCH=0` (hash textures every frame), `RSX_VCACHE=0` /
`RSX_VCACHE_CHECK=1` / `RSX_VC_WATCH_CHECK=1`, `RSX_BUF_POOL=0`,
`RSX_TEX_HEAPS=0` (a committed resource per texture), `RSX_VB_PAGES=0` (a
buffer per cached mesh), `DOD3_RENDER_TICK_HZ=40` (the title's idle tick:
movies on a 25 ms grid), `DOD3_LOAD_IDLE=0` (the loader only in its own
5 ms of a frame; `DOD3_LOAD_IDLE_LOG=1` says what it did in the limiter's
sleep), `RSX_SNAP_INCR=0` (full snapshot copies, on Direct3D 12 and on
Vulkan, whose engine otherwise swaps the target and its snapshot and draws
the draws in between again as copies. The Vulkan engine's older switches for
the copies themselves are still there, off unless set to 1:
`RSX_SNAPSHOT_ALPHA_REUSE`, `RSX_SNAPSHOT_DIRTY_RECTS`,
`RSX_SNAPSHOT_BOUNDS_BOX`, `RSX_SNAPSHOT_READER_CULL`,
`RSX_SNAPSHOT_SCOPED_BARRIERS`, `RSX_SNAPSHOT_IMAGE_BARRIERS`, described in
`ps3recomp/libs/video/rsx_vulkan_engine.c`; Chapter 5's boss parts ask for
200 to 560 copies a frame, and with those six "One" ran at 77 fps in place
of 46 at 1280x720. `RSX_SNAPSHOT_STATS=1` counts the copies a frame),
`SPU_TASK_POOL=0` (a thread per
task), `SPURS_TASKSET_SERIAL=01AA7700` (PhysX one task at a time),
`RSX_ASYNC_SHADERS=0` (build shaders on the walker), `RSX_ASYNC_OPAQUE_WAIT=0`
(an opaque draw whose pipeline is still building is skipped, as a blended
one is, instead of waited for; `[pipe-wait]` lines name the waits of 20 ms
or more), `RSX_QUERY_NOSYNC=1`,
`RSX_SUBMIT_EVERY=0` (the frame to the GPU at fences and the present only;
`<n>`: every n records, default 256; Linux's Vulkan engine has its own,
`RSX_VK_SUBMIT_EVERY`, default 0: on a Steam Deck 256 measured nothing and
doubled the frames over 25 ms), `DOD3_TIMERSLACK_NS=<n>` (Linux: every
thread's timer slack, default 1; 0 the kernel's 50 us),
`RSX_PACE_SPIN_US=<n>` (Linux: the present pace spins the last n us before a
present instead of sleeping, default 120, the old 350; past 50 its last sleep
also ends n-50 us early), `RSX_VK_FEED_SPIN=<n>` (Vulkan: the idle encoder
thread polls n times before it sleeps, default 200 on Linux, 2000 elsewhere),
`DOD3_VBLANK_MULT=<n>` / `DOD3_VBLANK_HZ=<hz>`,
`DOD3_FIFO_SLEEP_MS=<n>`, `DOD3_FAST_POLL_LR=<hex>` (0 for none), `DOD3_RT_IDLE_US=0` (the render thread's idle command-ring poll at the guest's 30 us throughout; default 250 after 16 empty polls),
`PS3RECOMP_RSX_ENGINE=vtable` (the toolkit's old RSX path),
`RSX_ENGINE_SLOW=1` (the draw engine's per-draw paths before its cache
indexes and single fragment-program pass), `RSX_VCACHE_PROMOTE=0` (no
buffer of its own for a reused vertex-cache entry under 64 KB),
`RSX_D3D12_REBIND=1` (every draw sets all its state), `RSX_BIND_UNREAD=1`
(every texture unit that is on bound, sampled or not), `GCM_FIFO_PACKETS=0`
(every command packet through the walker's loop, none handed to the draw
engine whole), `RSX_VK_ENCODER=0` (Vulkan: no encoder thread, everything
encoded at the submit), `RSX_ENCODE_THREAD=0` (Direct3D 12: the same; the
encoder thread is not used while an upscaler, frame generation or ReShade
is on anyway), `RSX_DEPTH_DONT_CARE=1` (Vulkan: once a second, a
`[depth-dont-care]` line says how many depth stores of a frame could have
been skipped and whether the image was cleared, read or simply not touched
again; nothing changes), `RSX_DEPTH_DONT_CARE=2` (the stores are skipped, but
only when the records of the same submit prove the depth dead: a whole
depth+stencil clear before anything loads or samples it again; it turns the
encoder thread off; in Drakengard 3 neither mode finds a store to skip, so
leave it at 0), `RSX_VK_REBIND=1` (Vulkan: every draw sets
everything), `RSX_VP_FLOW=loop` (a vertex program that only branches forward
as a loop over its blocks again, not straight-line code, as before 0.7.2:
the translucent materials' programs, which in that form drew fire, smoke,
blood and dust in solid cyan, white, blue and magenta on Intel graphics
under Direct3D 12, issue #41).

On by default where the renderer has `submit_fenced` (Metal): `RSX_QUERY_ASYNC` (0 waits at the fence as before; the label of a fence that follows
occlusion queries is held back until the GPU is past the queries and their
counts are written, and lands from the backend's completion, while the walker
goes on; any later label, semaphore, reference or flip waits for it to land,
so the title sees them in FIFO order. Metal only for now: a backend with
`submit_fenced`. Chapter 5's "One", uncapped on an M1 Pro: 78 fps against 73,
frames over 25 ms 9.7 per 1000 against 22.2; the chapter 1 battle at 60 fps:
3.0 against 10.1. `DOD3_AB=queryasync` switches it in a run).

To look: `RSX_SUBMIT_TRACE=<ms>`
(Direct3D 12: every frame longer than that, submit by submit, with each wait
of the walker's; 0 for every frame) and `RSX_VK_STATS=<n>` (Vulkan: every n
presents, the driver calls a frame came to and the time spent encoding,
submitting and waiting).

`DOD3_CRT_FMA3=0` (Windows) has the C runtime's `fma()` do without the FMA3
instruction from the start, as on a processor that lacks it: what a NoAVX2
build's lifted code runs there. `tools/check_noavx2.sh <program>` lists the
FMA, AVX2 and BMI2 instructions a NoAVX2 build holds outside code that asks
the processor first ([BUILDING.md](BUILDING.md#the-noavx2-build)).

The Direct3D 12 renderer's first line about the device says whether it
relaxes the alignment of buffer-to-texture copies (`relaxed copy alignment:
yes|no`): Windows 11's runtime with a current driver does, Windows 10's does
not, and on such a system a copy off 512 bytes makes Direct3D reject the
whole command list, after which the renderer draws nothing more (the picture
freezes, the game runs on). `RSX_D3D12_STRICT_COPY=1` holds a relaxing system
to the strict rule, to see on one machine what the other kind does; with
`RSX_D3D12_STAGE_ALIGN=256` the stage is aligned as it was before 0.2.5,
which reproduces the freeze on the first loading screen.

`PS3_VERBOSE=1` turns the runtime's per-event log back on (it is off here:
two lines per SPURS job at 2,700 jobs a second).

## The lift's switches

The lifter reads a handful of switches from its environment, each turning
one part of the registers-in-locals form off (`ps3recomp/docs/PPU_RECOMP.md`
lists them: `PPU_NV_DIRTY`, `PPU_NV_LIVE`, `PPU_NV_FLAGS`, `PPU_NV_VRALL`,
`PPU_FRAME_ENTRY`, `PPU_VM_RUNS`, `PPU_DRAIN_ELIDE`, `PPU_VM_BASE_LOCAL`).
To find the part a fault is in, lift with one of them into a folder of its
own and configure a build folder for it (`-DRECOMP_DIR=<folder>`).

`PPU_NV_VERIFY=1` lifts the self-checking form: a register a write-back
leaves out is compared with the register file or, where nothing should read
it, replaced there by a marker (`BAD0...`), and every load and store of a
run checks the address it was handed. The checks cost the game's own
threads about a third more CPU (the hub at 193 frames a second instead of
205). A clean log has no `nv-verify` line; marker values in the scratch
registers of a register dump are expected.

`SPU_COH_PAGES=1` (when the game runs) names each 64 KiB page in which an
SPU reserves a line for the first time: stores to such a page take the
runtime's function from then on.

## The installer and the menu patch

- `DOD3_INSTALL_BASE=<dir>`: install into and run from another folder.
- `DOD3_SETUP_ADD=<file>|<file>...`, `DOD3_SETUP_AUTO=<n>` (press the
  primary button of the next n pages), `DOD3_SETUP_GRAB=<prefix>` (save every
  page as `<prefix>_<n>.ppm`, at the page's 40th frame or
  `DOD3_SETUP_GRAB_AT=<frame>`): the setup driven without a hand on it.
  `DOD3_SETUP_FIND=1` presses Find My Files Automatically on its first page,
  which opens the device setup's pages (below) in its window.
  `DOD3_SETUP_PAGE=ps5` opens the setup on Prepare for PS5, with
  `DOD3_SETUP_PS5_PORT=<folder>` as the port's PS5 folder (by default a
  `PPSA93100` beside the installed game, if it has an `eboot.bin`) and
  `DOD3_SETUP_PS5_DIR=<folder>` as the folder it writes `PPSA93100` in (by
  default `ps5` in the install's folder); [CONSOLES.md](CONSOLES.md#a-folder-the-usual-way)
  has what it writes.
- The device setup (`src/ui/device_setup.cpp`: the setup of a console, a
  handheld or a phone, which looks for the files instead of asking for them;
  [CONSOLES.md](CONSOLES.md#the-device-setup)) on a desktop build:
  `DOD3_DEVICE_UI=1` makes it the setup, in the desktop's own window, where a
  mouse stands in for a finger (a click is a tap, a drag scrolls) and a
  controller is a console's pad. `DOD3_DEVICE_INSTALL_DIR=<folder>` is its
  install folder (by default `install` in the folder the game is installed
  to), the only place it looks in by itself;
  `DOD3_DEVICE_ROOTS=<folder>|<folder>...` adds folders as if the player had
  pointed at each with Look in Another Folder (a test's switch).
  `DOD3_DEVICE_DENSITY=<k>` is the screen's density as a phone reports it
  (2.6 with `DOD3_UI_SIZE=2400x1080` is a phone's screen) and
  `DOD3_UI_SAFE=<left>,<top>,<right>,<bottom>`, in the pages' units, a
  phone's camera cutout; `DOD3_DEVICE_PAD=1` draws the focus from the first
  frame as on a console; `DOD3_DEVICE_PICK=1` lets the system's file dialogs
  stand in for a platform's own pickers, `DOD3_DEVICE_PICK_HINT=<sentence>`
  for the platform's sentence about them, `DOD3_DEVICE_NO_FOLDER=1` for a
  platform that has no install folder to point the player to, and
  `DOD3_DEVICE_DELETE_ANY=1` lets the Done page offer every source for
  deleting, as a phone does its picked documents (the switches of those
  outside the install folder start off).
  `DOD3_TOUCH=1` makes the pointer a finger in every window of the launcher
  and the setup (a press counts when it is let go where it went down, a drag
  scrolls); `DOD3_TOUCH=0` never does, also where Steam's game mode would
  (it is on by itself with `GAMESCOPE_WAYLAND_DISPLAY` set,
  `XDG_CURRENT_DESKTOP=gamescope` or `SteamDeck=1`, where the touch screen
  can arrive as a mouse). `DOD3_DEVICE_SCRIPT=<step>;<step>...` feeds it
  input as a pad and a touch screen would and takes pictures: `page
  files|pick|browse|installing|done|failed` (wait for that page), `wait
  <frames>`, `pad up|down|left|right|a|b`, `tap <x> <y>`, `drag <x0> <y0> <x1>
  <y1>` (in the pages' units, 1280 x 720 for a window of that shape), `retap`
  (a tap where the last one was, sent with no position, as a touch screen
  sends it), `grab <name>` (`<DOD3_SETUP_GRAB>_<name>.ppm`) and `quit`. While
  a script runs, the Windows window takes nothing from the real pointer or the
  real pad, so a run is the same with someone at the computer (without a
  script, the pad counts only while the window has the focus). On Windows
  `DOD3_UI_SIZE=<width>x<height>` gives the window's inside that size in
  pixels, larger than the screen if need be. `dod3 --scan <folder>...` prints
  what the device setup would find in those folders and installs nothing
  (`--cap-ms=<n>` before the folders gives each that long at most), and
  `dod3 --selftest` (or `dod3 --scan --selftest`) checks the scan, the
  reading of the disc's file list and the platform's side of it on a
  made-up tree in the temporary folder. The game -- a disc, an image, the
  PSN package -- is taken only whole: each file its own list
  (`PS3_GAME/USRDIR/SQEX03GAME/PS3TOC.TXT`) names, with its size, and an
  image as long as its files reach; `DOD3_DISC_CHECK=0` takes it without
  that (a test copy without its movies). On
  Android, which has no command line, `DOD3_SETUP=1` in `dod3.env` opens the
  setup with the game installed, as `--setup` does elsewhere.
- The launcher's: `DOD3_LAUNCHER_OPEN=mods|dlc|settings[:<tab>]|trophies|update|credits`
  (open on that page), `DOD3_LAUNCHER_SCROLL=<n>` (the settings list scrolled
  that far, for a grab of its lower rows), `DOD3_LAUNCHER_ADD=<file>|<file>...` (add those files, as Add
  Files does), `DOD3_LAUNCHER_KEYS=<key>,<key>...` (press them one by one: Up,
  Down, Left, Right, Space, Enter, Esc, Tab, Q, L1, R1),
  `DOD3_LAUNCHER_SWITCH=spanish:on|spanish:off` (or `<id>:on|off` for any
  other mod, by its id in `game/mods/installed.txt`; a refusal is printed),
  `DOD3_LAUNCHER_REMOVE=spanish|undub|<id>`, `DOD3_LAUNCHER_AUTO=quit|install`
  (close once settled, or once the install ends, printing `[launcher]
  done` or `failed`); `DOD3_SETUP_GRAB=<prefix>` saves its picture as
  `<prefix>_0.ppm`. `DOD3_LAUNCHER=0|1` overrides the setting.
- The two windows' language: `DOD3_UI_LANGUAGE=<code>` (a translation in `lang/`, or in a `lang` folder beside
  the executable; `en` is English). Set in the environment, it also keeps the first start's language page away,
  which otherwise opens before anything else while `dod3.ini` has no `DOD3_UI_LANGUAGE` (in the setup it counts
  as a page for `DOD3_SETUP_AUTO`). `python tools/lang.py pseudo <folder>/lang/qps.po` writes a made-up
  translation of every string (accented, a third longer, Cyrillic at its end): with `DOD3_UI_LANGUAGE=qps`, what
  a page still shows in plain English was not marked for translation, and what is cut off does not fit;
  `DOD3_UI_LANGUAGE_LOG=1` prints each string the language in use has no line for (`[lang] no translation:`).
- The updater's (Windows, macOS, Linux and Android, `src/install/update.cpp`):
  `DOD3_UPDATE_API=<file>` reads the release list from a file instead of
  GitHub, `DOD3_UPDATE_AS=<version>` has the program take itself for that
  version, and `DOD3_UPDATE_ZIP=<file>` uses a local zip, Linux tarball or
  Android APK. The asset size and SHA-256 in the release list must match.
  For an Android test, use an APK signed with the same debug key as the
  test install. Cancel in Android and check the launcher offers Retry.
  Retry, confirm, then reopen the app and check the installed version.
  `RECOMPLAUNCHER=1` in the environment (RecompLauncher and Quiver Launcher
  set it) leaves the check and the Check for Updates row out: that launcher
  updates the game.
- Other launchers: `dod3 --prepare --game=<file> --update=<file>
  [--dlc<N>=<file> ...]` is the setup with no window (`prepare_cli`,
  `src/install/install.cpp`; it prints `progress <0 to 1> <step>` lines), and
  `recomplauncher.json` says how it is called. `RL_SESSION` (RecompLauncher's
  pipe) starts the achievements (`DOD3_RL_ACH_PREVIEW`, above).
- The free camera and the photo mode: `DOD3_FREECAM_LOG=1` (where the
  camera is, twice a second), `DOD3_FREECAM_TEST_FILE=<path>` (the key names
  in the file count as held), `DOD3_MOUSE_TEST_FILE=<path>` (its look), and
  `DOD3_PHOTOMODE_TEST_FILE=<path>` (commands for the panel):
  [FREECAM.md](FREECAM.md), [PHOTOMODE.md](PHOTOMODE.md).
- The engine's own switches (`src/patches/sysset.cpp`):
  `DOD3_SYSSET=Name=value[,Name=value...]` applies INI settings once the INI
  is loaded, `DOD3_SYSSET_FILE=<path>` applies a file's lines each time it
  changes, `DOD3_SYSSET_DUMP=1` logs every value.
- `DOD3_STEP_LOG=1`: each jump of the player's pawn, its height and its
  1/60 s steps, whole and part (`2`: every step of it too);
  `DOD3_STEP_GRAVITY=0`: gravity in a part step as the title has it, a
  whole step's worth (jumps lose height above 60 fps).
- `DOD3_PROJECTILE_LOG=1`: each projectile the range rule sends to its
  end; `DOD3_PROJECTILE_EXPIRY=0`: that rule as the title has it, the
  10 ms set again on every update (above 100 fps the projectile never
  ends and the dragon's homing volley does not fire; the log then counts
  the updates in a row).
- `DOD3_GAUGE_LOG=1`: about once a second while the Intoner gauge runs
  down, what was taken off it and in how many frames;
  `DOD3_GAUGE_DRAIN=0`: the drain as the title has it, each frame's share
  cut to a whole number (slower above 30 fps, none above 150).
- `DOD3_TEXT_REVEAL_LOG=1`: each text that is uncovered a letter at a time
  (a talk window's line, a result message, a quest's outline in the book),
  once its last letter is full: its letters, the step, the time and the
  calls it took; `DOD3_TEXT_REVEAL=0`: the wave as the title has it, a step
  a frame (twice the console's speed at 60 fps, four times at 120).
- `DOD3_CAMERA_PUSH_LOG=1`: at most ten times a second, the frames in which
  the player's pawn is inside the radius its boxed-in camera pushes it out
  of: the distance, the radius, the share and the frame's factor;
  `DOD3_CAMERA_PUSH=0`: the push as the title has it, the same share every
  frame (twice as fast at 60 fps as at the console's 30).
- In a build made with `-DDOD3_FW_LIBSRE=ON` (it holds the console's own
  SPURS queue routines beside the port's; [BUILDING.md](BUILDING.md)):
  `DOD3_LIBSRE_CHECK=1` runs each routine 200,000 times on made-up queues
  when the title makes its first queue, once as the console has it and once
  as the port does, and prints a line a routine and the first differences
  (`=<n>`: n times); `DOD3_LIBSRE=fw` has the title's own calls go to the
  console's routines.
- `DOD3_MENU_LANGUAGE=<code>` (es, fr, en, or any catalogue's): the
  port's in-game pages in that language whatever is installed or set (its
  `in-game` entries, docs/TRANSLATING.md); the log's `[menu] the Settings
  pages in ...` says which language they use and why. `PS3_LANG=<code>`: the console
  language the title is told, over `DOD3_LANGUAGE` (the data has `en` and
  `fr` only; `[cellSysutil] system language` in the log is the answer). `DOD3_MODS_LOG=1`: every path the mods serve, not
  only the first 48.
- `PS3_VFS_OVERLAY=<dir>` with `DOD3_SHA_OVERRIDE=<package>=<sha1>`: run with
  a menu patch made by `tools/menu_patch.py <dir>` without rebuilding its
  header. `python tools/ue3 dis <package> <Class> [Function]` disassembles
  any script; `python tools/ue3 diff <dir a> <dir b>` compares two builds'.
- `DOD3_FOCUS_FILE=<path>`: "out of focus" is the existence of that file, for
  testing `DOD3_UNFOCUSED`.
- `DOD3_LOG_FILE=1` writes `dod3.log` even with a console.
- `DOD3_CAM_LOG=1`: a line a frame with the view's rotation, the camera
  stick's value, the mouse's share and the frame time (the script reports
  the view through the settings bridge). `DOD3_CAM_TEST_FILE=<path>` adds
  the two numbers in the file to the camera stick's values, read 50 times
  a second: how the camera's response was measured
  (`src/input/camera.cpp`). `DOD3_KBM_LOG=1`: a line whenever what the keys
  and mouse buttons hold as a pad changes.
- `DOD3_MENU_MOUSE_LOG=1`: the mouse in the menus (`src/input/menu_mouse.cpp`):
  each menu that draws the common cursor (its number in `tools/menu_patch.py`'s
  `MOUSE_MENUS`), each move of the cursor towards the pointer step by step
  and why it ended, each entry set directly, each click, and the mode as it
  changes (play, a menu, no menu); `=2` adds each hit test (the entries'
  places) and each sound held back. The window says which size of the
  port's pointer it made (`[host mouse] the port's cursor, 32 pixels`);
  `DOD3_MENU_CURSOR=0` keeps the system's arrow. `DOD3_MOUSE_FILE=<path>` stands for the system's pointer, without
  the window's focus: a line `<x> <y> <buttons> [<wheel>]` (x and y fractions
  of the window; buttons 1 left, 2 right) or `hud <x> <y> <buttons> [<wheel>]`
  in the HUD's 1280x720; the wheel's notches count once each time the line
  changes (end it with a comment such as `#3` to change it).
- `PS3RECOMP_METAL_EVENT_FILE=<path>` (macOS): keys, modifiers, mouse
  motion, buttons and the wheel from a file, for a run with no one at the
  keyboard. When the file appears its lines (`key <keycode> <1|0>`,
  `flags <modifier flags>`, `move <dx> <dy>`, `button <n> <1|0>`,
  `wheel <notches>`) are sent to the window as events, through the same
  code as the real ones, and the file is removed.
- `DOD3_PROMPTS_CYCLE=<seconds>`: step through every set of button prompts
  (`src/patches/prompts.cpp`), to look at the atlases on any screen that
  shows buttons. `python tools/ue3 info <package> 99999` lists a package's
  exports, its textures and menu layouts among them, when one more needs
  finding.
- `DOD3_PROMPTS_LOG=1`: a line for each of the game's textures a prompt set
  answered and for each line of text it reworded, once each; `2` also
  prints the hash of every texture of a listed size that is none of them
  (a texture that should have swapped and did not: compare with `kTarget`).
  `DOD3_PROMPTS_TEXT=0` leaves the game's text as it is (the textures still
  follow the set).
