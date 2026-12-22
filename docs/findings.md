# Findings

The non-obvious behaviour behind the port's fixes and defaults, by subsystem. Addresses are guest
virtual addresses in `default.xbe` (base `0x10000`). Fixes marked "SDK" live in the runtime submodule;
the rest are in this repo (`src/game/hooks.cpp`, `src/common/game_info.cpp`).

## CPU and kernel

- **Flags across calls (SDK).** The C runtime's `asin` (`0x30339C`) calls a helper (`0x3055E8`) that
  sets ZF, returns, and branches on it at `0x3033B9`. The recompiler had dropped flags at `ret`, so
  `asin` returned wrong angles on about 40% of calls. The pass-lead solver
  (`0xEB3E0` > `0xEDB80` > `0xEAD40`) then made CPU quarterbacks throw to the sideline or their own end
  zone. Flags are now saved before calls and at `ret`, and reloaded after calls.
- **Critical sections (SDK).** A spin in `RtlEnterCriticalSection` claimed the section, backed out and
  claimed it again. A release in that window signalled the event with no waiter, so the next waiter
  ran while the owner still held the section. The game's disc job queue (section `0x483314`, worker
  `0x23CD50`) lost a read, and the intro movie loop (`0x2E9A90`) polled forever. The spin now happens
  before claiming.
- **One virtual clock (SDK).** The tick count, interrupt time, system time, performance counter and
  `rdtsc` all follow one piecewise-linear clock, so a speed change never makes them jump or disagree.
  `XBE_TIME_SCALE` scales all of them.
- **Kernel imports.** All 163 kernel imports have runtime entries. No code pointer found in code or
  data falls outside the 21,590 recompiled functions; pointers computed at run time aren't covered.

## Storage and boot

- **Disc authentication.** The XAPI startup (`0x2C4DA5`) authenticates the disc (`0x2C4BCB`) before it
  maps T: and U:. With no disc that failed, and the game showed "hard disk is unusable". The check is
  replaced with success; the title then maps D:, T:, U: and Z: itself. `NCAA_TRACE_XAPIINIT` traces it.
- **Progress popups.** The message builder `0x1F1110` writes a message's text and button list. Progress
  messages (Loading, Saving, Deleting, Checking) have no buttons. The popup is screen 8, layer 4, in the
  UIStudio screen stack walked by `0x256650`. The Load "Location" picker is screen 8, layers 3 and 6, so
  only layer 4 is hidden. Option `hide_progress_popups` (default on) hides progress popups.
  `NCAA_TRACE_POPUPS` traces them.
- **Minimum display time.** UI command 0x187 stamps the game's stopwatch, and command 0x186 holds a
  message up for 162 ticks (2.7 s). Option `skip_message_hold` (default on) answers 0x186 at once.
  Option `fast_boot_storage` (default on) runs 8x while a hidden popup is up before the first main
  menu. START to the main menu takes about 1.2 s.

## Input

- **Empty ports (SDK).** The pad poll (`0x248E40`) copies `XInputGetState` output without checking the
  result, and the title counts the handles it opens. `XInputOpen` now fails on an empty port, and
  `XInputGetState` zeroes the state of a disconnected pad. Before that, phantom pads scrolled Team
  Select and moved the default controller side.
- **Pressure.** `0x248E40` is the game's only `XInputGetState` call (`0x248E97`). It zeroes A, B, X, Y,
  Black and White below 32, and passes all eight analog bytes on as signed pressure. The triggers aren't
  thresholded. So the host sends trigger travel unchanged and 255 for a digital press, with no host
  dead zone.
- **Controls.** White before the snap is Coach's Cam (with routes if Black is held). Black throws the
  ball away when passing, laterals when running, and strips on defense. Y shows the receiver icons or,
  at the line, starts a hot route; X starts an audible.

## Rendering

- **Batch record and replay (SDK).** The field and stadium draw through record-once, replay-every-frame
  push-buffer batches:
  - `0x2228B0` begins a batch, `0x222540` ends it, and `0x222950` replays it through `0x23A30`.
  - Because D3D8 calls are high-level emulated, nothing was written into the recorded buffer. The
    runtime now keeps a host command list per batch, captured between `0x23CD0` and `0x23D40` and
    re-issued at `0x23A30`.
  - Each call's data (matrices, constants, viewports) is copied when it's recorded, as the hardware
    does. So are the deferred render and texture states and the cull mode. With live values read at
    replay time, the scene went black, yard lines vanished and the turf lost filtering.
- **Coplanar field layers.** The field's base mesh (3526 indices) and grass (190 indices) lie at z = 0
  with depth test LESS:
  - Rounding let the base win ties in wedges. The reference emulator shows the same bands.
  - Vulkan uses reversed depth (`XBE_VK_REVERSED_Z`). It removes the precision loss near 1.0 that made
    the turf overlay flash, and the turf is clean with the game's own LESS.
  - Player shadows need that LESS. Their meshes are flattened onto one plane; with ties passing,
    overlapping triangles darkened twice and shadows on grass turned near-navy.
  - With reversed depth off, passing ties (`XBE_VK_ZLESS_AS_LEQUAL`) and a per-mesh bias
    (`XBE_VK_ZBIAS_INDEXED`) stand in.
  - Each player has four shadows, cast in four directions, drawn with depth offsets of 0, -1, -2 and -3
    steps so they darken where they cross. On a 32-bit float buffer with reversed depth, Vulkan's own
    constant offset rounds away there, so the vertex shader adds it.
- **Fog a vertex program doesn't write (SDK).** The player shadow program never writes `oFog`. The
  runtime started it at 0, full fog, so shadows on snow blended to the fog colour and all but
  disappeared. It now starts at 1, no fog. The console carries over the fog of earlier vertices, with no
  stable pattern for vertices fetched from memory.
- **Immediate mode keeps attributes (SDK).** The light-flare routine (`0x202190`, called for each flare
  object from `0x1230F0`) sets the flare's fade colour before `Begin`. The runtime had kept only
  attributes written between `Begin` and `End`, so hidden flares (fade 0) drew full white, through
  walls. Attributes set outside a primitive now carry into the next one, as on the GPU.
- **Visibility tests (SDK).** A flare's test draws one point, which is one host fragment at the scaled
  resolution. Dividing the host count by the scale rounded it to 0, so every flare read as hidden. The
  result is now at least 1 when any fragment was drawn.
- **Visibility reports without a GPU wait (SDK).** Each report used to submit the commands so far and
  wait for the GPU, 2–5 times a frame on the field (the light flares), which a slower GPU turned into
  10–12 ms of title waiting a frame. A report is now written once the GPU is past its draws, and
  the title sees it pending until then. At 1080, title waits fell to 0.06 ms a frame on D3D12 and
  0.5 ms on Vulkan, and slow presents fell from 994 to 10 and from 201 to 21. The flares look the
  same. The title tests each light about a third as often, since it starts the next test only once
  the last report is complete. `XBE_VIS_ASYNC=0` restores the wait.
- **Tunnel ceiling light.** The logo swap `0x215520` (from `0x20DBA0`, material 14) re-initialises the
  model's texture record through `0x21E9E0`, indexed by texture number. In the tunnel pack, material
  11 reuses a texture, so the record it hit was the ceiling light's, and the light showed the team logo.
  The hook gives the re-initialised record to the requested material and restores the other.
- **Point-size and layouts (SDK).** Vertex shaders write `PointSize`, and images move out of
  `UNDEFINED` before first use. Validation runs are clean.
- **Distant yard-line shimmer.**
  - The yard lines, sidelines, goal lines and hashes are blended strip meshes at z = 0, all on one
    128x64 texture with a single mip level, which the title samples with 4x anisotropy.
  - Near the far end a strip is under a pixel tall. Where it covers no pixel centre it isn't drawn
    at all, so the lines break up and pop as the camera pans.
  - That is geometric dropout. Ruled out: generated mip levels (no gain on slow pans), the
    anisotropy setting, and render scale (150% and 200% still shimmer when shown at 100%).
  - Conservative rasterisation of the strips keeps the far lines whole, but it fringes the
    sidelines, and on devices that rasterise degenerate triangles it draws the strips' joins.
  - Multisampling fixes it: at 4x, in one run alternating with 1x, the far-field flicker count drops
    31%, and the far lines stay whole and steady. It is the opt-in `msaa` setting (Vulkan); the
    default keeps the console's single-sample look.

## Audio (SDK)

- **Mix-bin headroom.** Bins start at 6 dB headroom (library defaults at `0x3113A7`), which wasn't
  applied before, so everything was 6 dB loud.
- **Pacing.** The mixer runs on the wall clock. Mixing inside the device callback read ahead of real
  time and overran the game's 50 ms channel rings, which clicked.
- **Stereo fold.** The fold-down is measured from the reference: front 0.245, centre 0.1771 a side,
  back 0.705 x 0.25.
- **In-game mixing.** In-game audio, commentary included, is mixed by the game itself into six looping
  48 kHz buffers, one per speaker bin. Commentary has no voice of its own. `XBE_TRACE_FILEIO_MATCH=spchdata`
  traces its archive reads.

## Performance (SDK)

- **Diagnostic switches.** Switch lookups went through the C runtime's `getenv` per draw. On Windows
  that takes a lock, and on Linux it scans the environment. They're now read once per call site.
- **Upload compare.** Vertex data is compared against a CPU copy, not read back from the GPU upload
  ring, which is uncached on some drivers.
- **Texture cache.** The texture cache is bounded: textures unused for 600 presents are evicted once it
  holds 2048.
- **Texture memory.** Sampled textures are sub-allocated from 64 MiB device-local blocks. A pregame
  scene cut creates 70–160 textures in one frame, and one `vkAllocateMemory` each (~0.45 ms apiece)
  was 70–75% of the cut's hitch. With blocks, the worst pregame frame fell from 107–143 ms to about
  35 ms on Windows.
- **Texture memory on Direct3D 12.** Textures are placed in shared 64 MiB heaps rather than each made
  as a committed resource. Creating a committed texture took about 0.6 ms; a placed one takes about
  0.03 ms. Scene changes on the way to the field create 100–170 textures at once. Their frames fell
  from 190–290 ms to under 100 ms.
- **Shader cache on Direct3D 12.** Compiled shaders are kept on disk between runs, as Vulkan keeps
  SPIR-V. Before, `D3DCompile` added about 1.3 s a run, in hitches of up to 650 ms. Caching the
  pipelines too (`ID3D12PipelineLibrary`) was tried and dropped: creating them is cheap here.
- **Direct3D 12 start stall.** A swap chain covering its whole monitor (borderless, or a window as
  large as the display) is promoted by Windows to independent flip. On some drivers that switch
  stopped presents for about 5 s about 8 frames into a start: in 6 of 20 windowed 1920×1080 starts and
  4 of 21 borderless starts on one machine, and never with a smaller window or on Vulkan. The back
  buffer is now one row short of such a window, so the compositor keeps drawing it. There were no
  stalls in 60 starts after the change, and the taskbar stays hidden. The cost is that full-screen
  Direct3D 12 can no longer tear with V-sync off or use variable refresh. A wait on a frame-latency
  waitable object was tried first: it hung for good about 11 s in.
- **GPU load.** `XBE_VK_TRACE_GPU_TIME` measures 4–10 ms of GPU time per present on the field, well
  inside a 60 Hz frame. The remaining hitches during play are the game's own CPU work at the snap
  (26–52 ms of title-thread CPU, more on slower CPUs).
- **Measuring pacing.** A periodic frame capture stalls the next present; see
  [testing.md](testing.md) for what to leave off.

## Game facts used by tests

- **Mode manager** (`0x7BA00`, traced by `XBE_TRACE_MODE`):
  - 1 pregame and coin toss, 2 on the field to the snap or kick, 3 play over
  - 4 presentation, huddle and cut-ins, 5 play call, 6 end-of-quarter menu, 7 post-game
- **The ball** in a Play Now game is at `0x81C60150` (yards; 60 ticks a second). A pass launches in
  `0xEBEE0`.
- **Snap timing.** After the huddle breaks, A does nothing until the offense has been set for a while: on the
  original (paired run, A every 3 s), the offense showed set at three presses in a row before one snapped, about
  9–10 s from the huddle breaking. The recomp's scripted games (`XBE_TRACE_BALLSNAP`, A every 0.5 s) snap 8–13 s
  after the first press on most offensive plays. Same rule; a slow player sees delay-of-game penalties on both.
- **Practice.** The quarterback throws to the primary receiver about 3 s after the snap if no throw
  button is pressed.
- **Jersey nameplates.** Some teams show no nameplate above the number. That's per-team presentation
  in the original.
