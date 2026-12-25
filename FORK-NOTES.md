# Fork notes

This is a modified version of OpenMW, based on the official **OpenMW 0.52.0** source (tag
`openmw-0.52.0`, dated 21 December 2026). Versions up to moc-8 were based on release candidate 2
(tag `openmw-52-rc2`); the final release was then merged in. It is not an official OpenMW release
and is not endorsed by the OpenMW project. Report problems with this fork here, not to the OpenMW
bug tracker.

## What changed

`git diff openmw-0.52.0` shows every modification to OpenMW.

Every file changed from OpenMW, or from kartoffels123's original commit, has a comment near the top
saying who modified it and the date of the latest change. When a file is changed again, that date
needs updating. `git log openmw-0.52.0.. -- <file>` shows a file's full history.

The translation files are the exception: the build rewrites them and drops comments, so their notice is
here instead. Modified by ItsThatNova: `files/lang/launcher_*.ts` (bg, de, en, fr, pl, ru, sv) and
`files/lang/wizard_*.ts` (the same seven languages), both on 2026-12-23.

| Commit | Author | Date | Change |
|---|---|---|---|
| Add software occlusion culling via Intel MOC | kartoffels123 | 2026-02-11 | Original implementation from [OpenMW merge request !5150](https://gitlab.com/OpenMW/openmw/-/merge_requests/5150) (commit `5b6208f6`), applied to RC2 with three merge conflicts resolved |
| Occlusion culling: correctness fixes, more occluders, shadow caster culling | ItsThatNova | 2026-12 | Camera-pass-only culling, conservative tests, building and terrain occluders, paged chunk culling, optional shadow caster culling (also leaves lights and other particle objects outside a shadow map out of it), adapted to RC2 |
| Fix unset light count when clustered lighting is on | ItsThatNova | 2026-12 | One-line fix for an uninitialised value in `components/sceneutil/lightmanager.cpp` |
| Add optional saved shader program cache | ItsThatNova | 2026-12 | `[Shaders] program cache` setting |
| Occlusion culling: x86-64 build guard, defaults on, clean-up | ItsThatNova | 2026-12 | Builds without the occlusion library on other processors; settings defaults and documentation |
| Occlusion culling: fixes from the pre-release review | ItsThatNova | 2026-12 | Corrections for unusual terrain settings, particles, billboards, stereo and other builds; bounding box occluders removed |
| Experimental: optional vertex buffers for model geometry | ItsThatNova | 2026-12 | `[Models] use vertex buffers` setting |
| Add an optional vertex array object per model geometry | ItsThatNova | 2026-12 | `[Models] use vertex array objects` setting |
| Fix vertex array object leaks and cover paged skinned models | ItsThatNova | 2026-12 | Corrections from a review of the two changes above |
| Use vertex buffers and vertex array objects by default | ItsThatNova | 2026-12 | Settings defaults and documentation |
| Launcher: add a Performance page for the settings of this fork | ItsThatNova | 2026-12 | On/off switches under Settings > Visuals > Performance |
| In-game options: add a shadow split ratio slider | ItsThatNova | 2026-12 | Exposes the existing `[Shadows] split point uniform logarithmic ratio` setting under Options > Video > Shadows |
| Report problems to this fork and add license notices | ItsThatNova | 2026-12 | Crash and error messages, the editor and the installation wizard point to this fork's issue page; the version text reads "OpenMW FoH Edition" with the release number (`getForkVersion()` in `components/version/version.cpp.in`), in a larger box in the main menu; a script collects the third-party licenses of a Windows package; a note in `extern/maskedoc/CMakeLists.txt` marks it as not Intel's file |
| In-game options: add distant terrain detail and texture size | ItsThatNova | 2026-12 | Exposes the existing `[Terrain] composite map level` and `composite map resolution` settings under Options > Video > Detail Level; they take effect after a restart |
| Add a dated change notice to every modified file | ItsThatNova | 2026-12 | A comment near the top of each file changed from OpenMW or from kartoffels123's original commit names who changed it and when (the translation files are listed above instead); no change to how the game runs |
| Record the time spent on CPU skinning in the frame stats | ItsThatNova | 2026-12 | Extra lines in the file named by `OPENMW_OSG_STATS_FILE`; nothing is timed without it |
| Speed up CPU skinning with SIMD instructions | ItsThatNova | 2026-12 | Characters and creatures from NIF models; `.dae` models are skinned by OpenSceneGraph as before. The results are equal, apart from the sign of some zeros. Also keeps skinned and morphed meshes from being rewritten while the previous frame may still be drawing them |
| Add skinning tests and store its time with the right frame | ItsThatNova | 2026-12 | Tests in `apps/components_tests/sceneutil/skinning.cpp`; frames with a loading screen listed the skinning time under another frame number; no change to how the game runs |
| Keep the selected shader in the post-processing menu | ItsThatNova | 2026-12 | A shader that a script switches on or off stays selected, and the settings shown are always the ones in use, also when the search text hides the shader |
| Give post-processing the normals of blended objects | ItsThatNova | 2026-12 | Solid-looking objects that use transparency blending had their own depth but the normals of what was behind them, so shapes behind them could show through in ambient occlusion and bounce light. Uses vertex normals. With antialiasing on, these objects are drawn once more for this. Not covered: parts less than half solid, blended objects that are not depth sorted, blended first-person parts and, with antialiasing on, objects seen through fainter blended ones |
| Turn vertex array objects off by default and give them their own launcher option | ItsThatNova | 2026-12 | *Faster Model Drawing*. After a report of a very low frame rate with an NVIDIA card while *Smooth Model Loading* was on, which then controlled both settings |
| Add an optional performance report | ItsThatNova | 2026-12 | `[General] performance report`, off by default, in the game's menu under Options > Preferences. Writes `performance-report.txt` with frame times, hitches and performance settings, picked one by one so that nothing personal gets in. The F3 display (`components/resource/stats.cpp`) no longer resets the engine times every frame. Tests in `apps/components_tests/misc/performancereport.cpp` |
| Draw merged objects without vertex array objects | ItsThatNova | 2026-12 | Paged objects that are merged into one use vertex buffers only, as they usually do in OpenMW |
| Add an option for the shadows of distant actors | ItsThatNova | 2026-12 | `[Shadows] distant actor shadows`, off by default, in the game's menu under Options > Video > Shadows. Off leaves NPCs and creatures out of the farthest shadow map outdoors |
| Add a size limit for distant shadows | ItsThatNova | 2026-12 | `[Shadows] distant shadow minimum size`, 128 by default (0 is off), in the game's menu under Options > Video > Shadows. Leaves smaller loose objects out of the farthest shadow map outdoors |
| Add soft shadows | ItsThatNova | 2026-12 | `[Shadows] shadow softness`, 0 (off) by default, in the game's menu under Options > Video > Shadows. Blends shadow edges in the shader |
| Add stable shadows | ItsThatNova | 2026-12 | `[Shadows] stable shadow maps`, off by default, in the game's menu under Options > Video > Shadows. Keeps shadow map pixels in place while the camera moves |

Occlusion culling, shadow caster culling and vertex buffers are **on by default**. To get stock
behaviour back, set `occlusion culling = false` under `[Camera]` and `use vertex buffers = false` under
`[Models]` in `settings.cfg`. Vertex array objects and the shader program cache are off by default.
With object shadows on, small objects are also left out of the farthest shadow map by default. Set
`distant shadow minimum size = 0` under `[Shadows]` to keep them all.
Shadow caster culling only does anything when shadows and terrain shadows are on, which stock
OpenMW leaves off.

### Settings

The main switches are in the OpenMW Launcher under Settings > Visuals > Performance. *Smooth Model
Loading* there controls vertex buffers, and *Faster Model Drawing* controls vertex array objects.
Changes apply the next time the game starts.

- `[Camera] occlusion culling` turns occlusion culling on or off. The other `occlusion ...` settings
  default to the tested combination (terrain, mesh planes, early planes, supplemental meshes,
  paged chunks, camera near clip, worker-thread terrain), so this one switch is normally all you
  need.
  Each is described in `files/settings-default.cfg` and
  `docs/source/reference/modding/settings/camera.rst`.
- `[Camera] occlusion culling planes` reads every static mesh each time the game starts. With a
  large mod list (about 21,000 meshes) this took 14 seconds on a fast 8-core desktop processor. Turn it
  off for a faster start, at the cost of buildings no longer hiding what is behind them.
- `[Camera] occlusion culling shadow casters` turns shadow caster culling on or off. It needs occlusion
  culling, terrain occlusion, shadows and terrain shadows to be on when the game starts.
- `[Camera] occlusion culling diagnostics` logs statistics and timings every few seconds.
- `[Models] use vertex buffers` keeps model geometry in vertex buffers instead of display lists. On the
  tested AMD driver, building display lists caused hitches whenever new models came into range.
- `[Models] use vertex array objects` lowers the processor time of drawing those models. It is off by
  default and has no effect with vertex buffers off. Turn it off again if the frame rate drops, or if
  models flicker, look distorted or go missing. In versions up to moc-9, *Smooth Model Loading* set this
  too, so a `settings.cfg` where that option was turned off and on again still has it on. The README has
  measurements and the reasons for the default.
- `[Shaders] program cache` turns on the saved shader cache (see
  `docs/source/reference/modding/settings/shaders.rst`).

- `[General] performance report` writes `performance-report.txt` next to `openmw.log`, for problem reports.
  It stops at 1 MB. Anything added to it must be free of personal data: no paths, and no names of files, mods
  or shaders.
- `[Shadows] distant actor shadows` applies straight away. Off removes the actor bit from the traversal mask
  of the last shadow map, outdoors and with more than one map. Where that map starts follows the split settings.
- `[Shadows] distant shadow minimum size` applies straight away. The shadow code puts the limit on the last
  shadow map's camera, outdoors and with more than one map, and `CellOcclusionCallback` skips whole objects whose
  bounds have a smaller radius. Merged scenery, terrain and actors are not affected.
- `[Shadows] stable shadow maps` applies straight away. Each map covers a sphere around its part of the view, turns
  only with the light, and moves by whole texels from its last position. Which casters are drawn is still decided by the
  view, but the split distances are fixed, so the number of casters can differ.
- `[Shadows] shadow softness` applies straight away, but compiles the shaders again. `shadows_fragment.glsl`
  weights the shadow map's texels with a tent that reaches 2 or 3 texels, using 4 or 9 bilinear lookups.
  The polygon offset factor grows with it to keep sloped surfaces from shadowing themselves, and shadow caster
  culling widens its test to cover the blur. The idea of placing
  bilinear lookups by weight is described in Ignacio Castaño's "Shadow Mapping Summary" (2013). The code is new.
  Shader packs that replace that file keep their own filter, but still get the larger polygon offset.

Three existing OpenMW settings also have controls in the game's own menu (Options > Video):

- Shadows tab: `[Shadows] split point uniform logarithmic ratio`, as *Shadow Split Ratio*. It
  applies straight away.
- Detail Level tab: `[Terrain] composite map level` and `composite map resolution`, as *Distant
  Terrain Detail* (-3 to 3) and *Distant Terrain Texture Size* (256 to 4096). They take effect after
  a restart, because the terrain reads them when it is created.

### Known limits

- Gaps narrower than one pixel of the occlusion buffer (about 2.5 screen pixels at 2560x1440) can
  be missed, so an object seen only through such a gap can disappear.
- Occlusion culling is off in stereo.
- Soft shadow edges of hidden casters can be cut off with a very long or unlimited shadow distance, a
  very low shadow map resolution, or replacement shaders that blur shadows widely. Turn off
  `occlusion culling shadow casters` if you see that.
- Stable shadows need a shader that only reads each map inside its valid region (`shadowRegionCoords`), as
  OpenMW's `shadows_fragment.glsl` does. The maps are larger than their part of the view, but only hold the
  casters for that part. A replacement that blends overlapping maps without that check loses shadows in bands.
- Vertex buffers and vertex array objects have only been tested on an AMD graphics card under Windows.
  With an NVIDIA card, a user reported a very low frame rate with both on, which went away with both
  off. Which of the two caused it is not known. If the game runs slowly, turn *Faster Model Drawing* off
  first, then *Smooth Model Loading*.
- On Linux and macOS, do not run two copies of the game at once with the shader program cache on: each
  can delete the other's saved programs.

## Platforms

Build steps for Windows are in [BUILDING.md](BUILDING.md).

Only **Windows x86-64** builds made with Visual Studio 2022 have been built and tested. Linux and
Intel Mac builds are set up to include occlusion culling too, but are untested. If the library
causes trouble there, configure with `-DOPENMW_USE_MOC=OFF`.

## Processor support (ARM)

Occlusion culling, and with it shadow caster culling, works only in **x86-64** builds. Nothing else
in this fork depends on the processor.

The reason is Intel's library in `extern/maskedoc`: it is written directly with x86 SIMD
instructions (SSE2, SSE4.1, AVX2 and AVX-512 through `immintrin.h`) and picks between them with
the x86 `cpuid` instruction. None of that exists on ARM.

The CMake option `OPENMW_USE_MOC` controls this. It is on for x86-64 and off otherwise, including
Apple Silicon and ARM Linux. When it is off:

- `extern/maskedoc` is not built or linked.
- `components/sceneutil/occlusionculling.cpp` compiles against a stand-in,
  `components/sceneutil/mocunavailable.hpp`, whose `Create()` always fails.
- If `occlusion culling` is on, the game notes that in its log at startup and runs exactly as with it off.
  Startup plane precaching is skipped too.

### Porting it to ARM

For anyone who wants occlusion culling on ARM, the work is in the library, not in this fork's
code. Everything outside `extern/maskedoc` uses only the small part of the library's interface
that `mocunavailable.hpp` lists: create and destroy, buffer resolution, near clip plane, clear,
merge, `RenderTriangles`, `TestRect`, `ComputePixelDepthBuffer` and `GetImplementation`.

1. **Provide a NEON version of the library.** Either:
   - translate the SSE2/SSE4.1 path to ARM NEON, by hand or with a header-only translation layer
     such as `sse2neon`. The 128-bit SSE path maps closely to NEON's 128-bit registers. Leave out
     AVX2 and AVX-512; or
   - use a third-party ARM port of Masked Occlusion Culling, if its license is compatible with the
     GPL-3.0 (Apache-2.0 is).
2. **Replace the x86 parts of `CompilerSpecific.inl`.** It includes `cpuid.h` and `immintrin.h` (or
   `intrin.h` on Windows) and contains inline `xgetbv` assembly. On ARM, include the NEON or
   translation header instead and leave out `__cpuidex` and `_xgetbv`. `memalign` and `malloc.h` may
   also need replacing on macOS.
3. **Replace the CPU detection.** `DetectCPUFeatures` in `MaskedOcclusionCulling.cpp` calls
   `__cpuidex`. Every 64-bit ARM processor has NEON, so on ARM it can return a fixed value: `SSE41`
   for a translated SSE4.1 path, or a new value added to the `Implementation` enum in
   `MaskedOcclusionCulling.h`.
4. **Remove the AVX versions.** `Create()` in the same file calls the AVX2 and AVX-512 factories.
   Leave those calls and their declarations out on ARM, or the link fails.
5. **Fix the build flags.** `extern/maskedoc/CMakeLists.txt` passes x86 flags (`-msse4.1`, `-mavx2`,
   `-mavx512f` and others, or `/arch:` with Visual Studio). On ARM, build only the main file, without
   them.
6. **Allow the option.** Widen the processor check in the top-level `CMakeLists.txt` that sets
   `OPENMW_USE_MOC_DEFAULT`, or configure with `-DOPENMW_USE_MOC=ON`.
7. **Test it.** Compare the occlusion buffer with an x86 build using
   `occlusion debug overlay = true`. Small rounding differences are expected, because ARM compilers
   may combine multiplications and additions. What matters is that nothing visible disappears.

Modified Intel files must carry a notice saying they were changed (Apache-2.0, section 4(b)).

## Credits

- **OpenMW** and its contributors: the engine this fork is based on. See `AUTHORS.md`.
- **kartoffels123**: the original Intel MOC occlusion culling implementation for OpenMW, which
  this fork builds on. That commit keeps its original author.
- **Intel Corporation**: [Masked Software Occlusion Culling](https://github.com/GameTechDev/MaskedOcclusionCulling),
  bundled in `extern/maskedoc` as kartoffels123 imported it.
- Shadow caster culling uses the idea from J. Bittner, O. Mattausch, A. Silvennoinen and
  M. Wimmer, "Shadow Caster Culling for Efficient Shadow Mapping", I3D 2011. No code from the
  paper is used.

## Licenses

- OpenMW, and therefore this fork as a whole, is licensed under the **GNU General Public License
  version 3**. See `LICENSE`.
- `extern/maskedoc` is Copyright 2017 Intel Corporation and licensed under the **Apache License
  2.0**. See `extern/maskedoc/license.txt`.
- Other bundled third-party files keep their own licenses and notices. `README.md` lists those
  of the fonts.
- Windows packages have a `licenses\third-party` folder with the license of every library they
  contain, written by `CI/collect-third-party-notices.ps1`. Releases also offer the source code of
  the LGPL libraries in the package as a separate download.

If you distribute builds of this fork, the GPL requires you to make the matching source code
available and to keep these license files and notices.

No game assets are included. You need to own Morrowind to play.
