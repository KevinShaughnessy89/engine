# Handoff: rendering performance (2026-12-20)

## Where things stand

- Goal: better framerate. This session added SSAO, terrain-patch and tree occlusion culling. Kevin's verdict after running it: worth "a few frames per second at best".
- A Tracy capture then showed why: the frame is GPU-bound, and the biggest cost (tree shadows) is untouched by occlusion culling.
- All of it is uncommitted, mixed in the working tree with earlier uncommitted changes (Tracy zones, SSAO sample slider and more). The culling work builds and runs.
- Caching for shadow cascade 0 was written after the capture below. **It has not been compiled, run or measured yet.**

## What the capture showed

Intel UHD 620, 1920x1080 at 60 Hz, vsync on (`glfwSwapInterval(1)`, `Game.cpp:225`).

Slow stretch (about 120-240 s into the trace, 100% render scale): about 8.6 fps, about 115 ms of GPU work per frame.

| GPU work | Approx. ms per frame |
|---|---|
| Trees in cascade 0 (Tracy zone `shadow: full trees`) | 22-28 |
| `InstancedObjects`, main pass (trees and ground cover) | 19-36 |
| Full-screen effects together (sky, bloom, water copy, combine, volumetrics, SSAO filter) | about 21 |
| `Grass` | 15-20 |
| `Terrain` | 2-17 |
| `occlusion: full trees` (trees in SSAO) | 4-9 |

CPU: `Renderer::cullInstances` takes about 20 ms per frame in total, and 50-70 ms in the busiest views. Each frame considers about 516,000 instances across 34 entities; roughly 5,000-30,000 survive.

- **Vsync hides gains.** Frame times sit on multiples of 16.7 ms (83, 100, 117, 133), so a 10 ms saving can show as nothing. Compare GPU zone times, not fps.
- **CPU culling is mostly hidden behind the GPU for now**, but would cap later gains.

## Not established

- **Whether occlusion culling pays for itself.** The trace has no stretch with it off; Kevin's toggle probably came after recording ended.
- **Whether `SceneDepth::hides` causes the high CPU culling time.** Suspected: early in the trace, in what looked like a much smaller window, culling took 7 ms with a similar visible count, and the test reads more texels at higher resolution. Not proven, since some of the cost is the scan of all 516,000 instances.
- **What the terrain patch culling saved.** There is no "before" capture.
- **Visual correctness.** Nobody has reported checking for trees popping in while strafing, missing ground along hilltops, or changed SSAO at silhouettes.

Reading the trace: render scale was 75% from about 275 s to the end, in a different spot, so don't compare it directly with the earlier part. Gaps in the `cull depth` zone are frames where all three readbacks were still pending, not the checkbox being off.

## What was changed

- **SSAO** (`OcclusionMapGenerator.cpp`, `ssao.frag`): skips anything beyond `DebugState::ssaoMaxDistance` (100 m, fading from 70 m), under about 2 px in radius, or less than about 5% visible. Now respects `Renderable::shouldRender`. Empty G-buffer pixels clear to far away instead of 0, which had darkened silhouettes.
- **`InstancedMesh::render`**: `leafBatches` now honour the first instance, instance count and index limit arguments, so SSAO can draw parts of the uploaded list.
- **Terrain patches** (`terrain.tesc`): drops patches off screen, facing well away, or past `maxPatchDistance` (set only by the SSAO pass; 0 means no limit). 2 m margin for bumps and snow.
- **Tree occlusion** (`SceneDepth` in `InstanceCulling.cpp`, `depthDownsample.frag`):
  - `capture()` shrinks scene depth to 8x8 blocks, keeping the farthest value, just before the Weather layer, then reads it back asynchronously (three pixel buffers with fences).
  - `readBack()` runs before `getBatches`.
  - `hides()` is called from `cullInstances` for the `InstancedObjects` and `TreeImposters` layers, and by SSAO.
  - Depth is a frame or more old. Occluders nearer than 3 m are ignored, and anything touching the old screen edge counts as visible.
- **Debug panel, Rendering tab**: SSAO Distance, Occlusion Culling checkbox, and counts of hidden instances and SSAO draws.

## Suggested next steps

1. **Confirm the shadow cost without code.** Shadow tab: lower "Tree Shadow LOD Distance" from 100 to about 35, so farther trees cast from flat quads. Watch the `shadow: full trees` zone.
2. **Build, check and measure the cascade 0 cache** (`ShadowMapGenerator.cpp`, `StaticShadow`).
   - Ground and trees go into a cached depth map, copied into cascade 0 each frame; models are drawn on top.
   - A second map is drawn in the background, one sixth of the trees per frame, then swapped in. It starts when the sun steps, the camera has moved 40% of the spare margin, or nearby chunks, trees or related settings change.
   - If the shown map stops covering the view, the new one is finished at once, which can hitch.
   - Cascade 0 is now centered on the camera so that looking around doesn't invalidate it. Its texels are about 30% larger, so near shadows are a little blurrier.
   - Shadow tab, "Cache Near Shadows": off redraws everything each frame. That costs more than the old code did, because the covered area grew, so compare against the capture above too.
   - Tracy zones: `static shadow slices` and `static shadow copy`.
   - Sun speed matters: each 0.2 degree step refreshes the cache. `dayDuration` in `SunHelper.hpp` went from 500 s to 7200 s (about an hour of daylight), so a step comes about every 4 s instead of every 0.28 s.
   - Cascades 1-3 still redraw one map per frame in turn.
   - Fading (also uncompiled): each cascade has two layers in the shadow array, previous and current, and fades between them over about one sun step so shadows drift instead of hopping. `CascadeMaps` holds the fade; cascade 0 has three cached maps so the next can be drawn during a fade.
   - `shadows.glsl` splits the same 9 taps between the two maps; single-tap users (leaves, grass, light shafts) switch map per spot, by noise.
   - With "Cache Near Shadows" off, cascade 0 doesn't fade, so near shadows hop again.
3. **Do a proper on/off capture of occlusion culling**, same spot, 100% render scale. Then make `hides()` cheaper, or remove it if it doesn't pay.
4. **Later candidates:** full-screen effects, grass, and fewer leaf cards in SSAO (the shadow pass already caps them with `shadowLeafCards`).

## Tracy

- Tools: `C:\dev\tools\tracy-capture.exe` and `C:\dev\tools\tracy-csvexport.exe` (`-g` for GPU zones, `-u -f <name>` for individual CPU zones).
- The capture timer starts on connection, so loading time counts. Record long enough to include every toggle.
- This session's trace, in a temp folder that may be cleared: `C:\Users\shaug\AppData\Local\Temp\claude\s\520028907797\scratchpad\after-culling.tracy`

## Lesson

The culling work was chosen by reading code and only measured afterwards. Measure before picking the next optimization.
