# Fork notes

This is a modified version of OpenMW, based on the official **OpenMW 0.52.0 RC2** source
(tag `openmw-52-rc2`). It is not an official OpenMW release and is not endorsed by the OpenMW
project. Report problems with this fork here, not to the OpenMW bug tracker.

## What changed

All changes are on top of the unmodified `openmw-52-rc2` tag, so `git diff openmw-52-rc2` shows
every modification.

| Commit | Author | Date | Change |
|---|---|---|---|
| Add software occlusion culling via Intel MOC | kartoffels123 | 2026-02-11 | Original implementation from [OpenMW merge request !5150](https://gitlab.com/OpenMW/openmw/-/merge_requests/5150) (commit `5b6208f6`), applied to RC2 with three merge conflicts resolved |
| Occlusion culling: correctness fixes, more occluders, shadow caster culling | ItsThatNova | 2026-12 | Camera-pass-only culling, conservative tests, building and terrain occluders, paged chunk culling, optional shadow caster culling, adapted to RC2 |
| Fix unset light count when clustered lighting is on | ItsThatNova | 2026-12 | One-line fix for an uninitialised value in `components/sceneutil/lightmanager.cpp` |
| Add optional saved shader program cache | ItsThatNova | 2026-12 | `[Shaders] program cache` setting |
| Occlusion culling: x86-64 build guard and clean-up | ItsThatNova | 2026-12 | Builds without the occlusion library on other processors; settings defaults and documentation |

Occlusion culling and shadow caster culling are **on by default**; set `occlusion culling = false`
in `settings.cfg` to get stock behaviour back. The shader program cache is off by default.
Shadow caster culling only does anything when shadows and terrain shadows are on, which stock
OpenMW leaves off.

### Settings

- `[Camera] occlusion culling` turns occlusion culling on or off. The other `occlusion ...` settings
  default to the tested combination (terrain, mesh planes, early planes, supplemental meshes,
  paged chunks, camera near clip, worker-thread terrain), so this one switch is normally all you
  need.
  Each is described in `files/settings-default.cfg`.
- `[Camera] occlusion culling shadow casters` turns shadow caster culling on or off. It needs occlusion
  culling, terrain occlusion, shadows and terrain shadows to be on when the game starts.
- `[Camera] occlusion culling diagnostics` logs statistics and timings every few seconds.
- `[Shaders] program cache` turns on the saved shader cache (see
  `docs/source/reference/modding/settings/shaders.rst`).

## Processor support (ARM)

Occlusion culling, and with it shadow caster culling, works only in **x86-64** builds (Windows,
Linux, Intel Macs). The rest of the fork, including the shader cache, works everywhere stock
OpenMW does.

The reason is Intel's library in `extern/maskedoc`: it is written directly with x86 SIMD
instructions (SSE2, SSE4.1, AVX2 and AVX-512 through `immintrin.h`) and picks between them with
the x86 `cpuid` instruction. None of that exists on ARM.

The CMake option `OPENMW_USE_MOC` controls this. It is on for x86-64 and off otherwise, including
Apple Silicon and ARM Linux. When it is off:

- `extern/maskedoc` is not built or linked.
- `components/sceneutil/occlusionculling.cpp` compiles against a stand-in,
  `components/sceneutil/mocunavailable.hpp`, whose `Create()` always fails.
- If `occlusion culling` is on, the game logs a warning at startup and runs exactly as with it off.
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
2. **Replace the CPU detection.** `DetectCPUFeatures` in `MaskedOcclusionCulling.cpp` calls
   `__cpuidex`; on ARM it should simply return the NEON implementation, since every 64-bit ARM
   processor has NEON.
3. **Fix the build flags.** `extern/maskedoc/CMakeLists.txt` passes `-msse2`, `-mavx2` and
   `-mavx512f`. On ARM, build only the main file without those flags.
4. **Allow the option.** Widen the processor check in the top-level `CMakeLists.txt` that sets
   `OPENMW_USE_MOC_DEFAULT`, or configure with `-DOPENMW_USE_MOC=ON`.
5. **Test it.** The library's own results must match the x86 build. Compare the occlusion buffer
   with `occlusion debug overlay = true`, and check for objects disappearing while they should be
   visible.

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
- Other bundled third-party files keep their own licenses, as listed in `README.md`.

If you distribute builds of this fork, the GPL requires you to make the matching source code
available and to keep these license files and notices.

No game assets are included. You need to own Morrowind to play.
