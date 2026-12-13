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

Every new feature is **off by default**. With default settings the game should behave like stock
RC2, apart from the light count fix.

### Settings

- `[Camera] occlusion culling` turns occlusion culling on. The other `occlusion ...` settings in
  `files/settings-default.cfg` choose which occluders are used and are documented there.
- `[Camera] occlusion culling shadow casters` turns on shadow caster culling.
- `[Shaders] program cache` turns on the saved shader cache (see
  `docs/source/reference/modding/settings/shaders.rst`).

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
