# SGSR2 (the Vulkan backend's temporal upscaler)

[Snapdragon Game Super Resolution 2](https://github.com/SnapdragonGameStudios/snapdragon-gsr)
is Qualcomm Innovation Center's temporal upscaler (BSD-3-Clause,
`ps3recomp/third_party/sgsr2/LICENSE.txt`). The Vulkan backend offers it on an
Adreno GPU only, as `RSX_UPSCALE = sgsr2`
([PLAYING.md](PLAYING.md) has the setting's row); a settings file that names
it on another GPU falls back to FSR 1.0, and the log says why.

The shaders are upstream's 2-pass fragment variant (`sgsr/v2`, commit
`d926f074bcb9d714e179f1ce0fcb9ee2eeb5074e`), vendored and ported in
`ps3recomp/third_party/sgsr2/`. The engine has no compute path, and this
variant needs none: two full-screen fragment passes, a single colour
attachment each, no MRT. `third_party/sgsr2/README.md` lists every port
change and the constant block field by field.

## A frame through it

The frame is drawn smaller than its place in the window
(`RSX_UPSCALE_QUALITY`, quality by default: 1.5 times smaller each way) and
the present rebuilds it (`rsx_vulkan_sgsr2.inc`):

| Pass | Reads | Writes |
| :--- | :--- | :--- |
| Convert | depth (R32F snapshot), velocity (null today), render size | motion and the depth-clip factor, RGBA16F, render size |
| Upscale | previous output (`s1`, linear), motion (`s0`, point), the frame's colour | the frame at the window's size, RGBA8 |

The convert pass needs no sampler: every tap is a `Load`. The upscale's output
is the next frame's history; two output-size images are used in turn, and
nothing is copied.

## Reprojection

`clipToPrevClip` is built from the title's view of this frame and of the last,
with the world translation the title applies and the sub-pixel offset of each
frame taken out and put back (`eng_sgsr2_upscale`). The offset is Halton (2, 3)
in pixels: eight phases at 1:1, more as the frame shrinks (64 at half size),
and it is the same `g_rsx_jitter` the draw engine adds to the draws of the
view. A still camera takes no offset -- the history is already resolved, and
the interface, which the title draws at the frame's own pixels without one,
would crawl under its edges.

Depth is the target the last depth-writing draw of the title's view used
(`EngRecord.view`), snapshotted as R32F at the frame's size through the
engine's depth resolve pass.

Velocity is a null texture today: object motion is not made on this backend
(`bind_vs_constants_prev`). Camera motion is exact; a moving character or prop
is reprojected as if it stood still, and the current frame's colour box clamps
it, so a fast one leaves a faint trail.

The history is dropped (`reset = 1`) when there is no last frame, the frame or
the window changed size, no view was recorded, or a present was skipped.

## Sharpening

SGSR2 does not sharpen its own output. `RSX_UPSCALE_SHARPNESS` runs FSR 1.0's
RCAS over the result, in the swap pass by default (`RSX_PRESENT_MERGE=0` keeps
it a separate pass); the history keeps the upscale's unsharpened output, so a
sharpened frame is not sharpened again. `RSX_FSR_SHARPNESS` sets the RCAS dial
on its own, as it does for FSR 1.0.

## When it does not run

- On a GPU that is not Adreno, `RSX_UPSCALE = sgsr2` is FSR 1.0.
- With `RSX_DYNRES` on: a dynamic-resolution step remakes the frame's targets
  and would remake the history with them, so the upscaler is left off and the
  scale belongs to the controller.
- With `RSX_HDR` on: the HDR present composes the SDR frame and the HDR plane
  separately, and SGSR2 runs on the SDR one only, so the frame keeps the
  filtered blit.
- When a shader, a pipeline, the depth snapshot, a history image or the view
  matrices are not there: the present keeps the filtered blit, and the log
  says so once. A half-made history is never presented.

## Limits

- The whole frame is upscaled, the interface included: the title draws its
  HUD into the same buffer, so text and icons accumulate in the history. A
  still camera resolves them cleanly; motion can ghost a little.
- Object motion is out (above): fast characters and props trail.
- The frame must be smaller than its place in the window; at a quality that
  draws it larger, the old path is used.

## Looking at it

`RSX_SGSR2_LOG=1` prints the first frames and every sixtieth: sizes, reset,
still count, jitter offset and the matrix that was handed on. `RSX_JITTER=0`
leaves the sub-pixel offsets out.

## Files

```
ps3recomp/third_party/sgsr2/
  LICENSE.txt              upstream BSD-3-Clause
  sgsr2_convert.fs         upstream GLSL, pass 1
  sgsr2_upscale.fs         upstream GLSL, pass 2
  sgsr2_vertex.vs          upstream GLSL vertex blit
  sgsr2_convert.hlsl       this port, pass 1
  sgsr2_upscale.hlsl       this port, pass 2
  sgsr2_hlsl.h             kSgsr2ConvertHLSL, kSgsr2UpscaleHLSL (generated)
  gen_sgsr2_hlsl.py        regenerates the header
  check.sh                 regenerates and validates both shaders
  README.md                provenance, port changes, constant block
  source.json              repo, commit, licence, hashes
```

`check.sh` needs `python3` and `glslangValidator`.
