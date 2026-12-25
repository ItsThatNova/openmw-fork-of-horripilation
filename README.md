<!-- Modified by ItsThatNova, 2026-12-24. See FORK-NOTES.md. -->

OpenMW: Fork of Horripilation Edition
=====================================

**A modified version of OpenMW 0.52.0 that aims for smoother, faster play in busy outdoor areas.**

It skips drawing things you can't see, and avoids a cause of stutter when new areas come into view. It does not change gameplay, and uses the same saves, mods and settings folder as regular OpenMW. This is not an official OpenMW release: please report problems with it [here](https://github.com/ItsThatNova/openmw-fork-of-horripilation/issues), not to the OpenMW project.

**Based on OpenMW 0.52.0**, the final release (tagged 21 December 2026). Versions up to moc-8 were based on release candidate 2.

**New name:** this project used to be called OpenMW MOC Nova. Versions up to moc-9 still show that name in the game's menu and in their file names. Later versions are called **OpenMW FoH Edition**, starting with number 10.

Download
--------

A ready-made build for **Windows x64** is on the [Releases page](https://github.com/ItsThatNova/openmw-fork-of-horripilation/releases). Download the file ending in `-win64.zip`, extract it to a new folder (not over an existing OpenMW installation) and run `openmw-launcher.exe` from there. Each release also has the source code, and a separate download with the source code of the LGPL libraries the build contains.

It uses the same settings and saves as any other OpenMW 0.52 installation on the same PC (`Documents\My Games\OpenMW` on Windows). Saves made with 0.52 can't be loaded by 0.51 or older, so consider backing up that folder first. To build it yourself, see [BUILDING.md](BUILDING.md).

What is different from OpenMW 0.52.0
------------------------------------

| Feature | What it does | By default |
|---|---|---|
| **Occlusion culling** | Skips objects that are completely hidden behind terrain or buildings. Works outdoors only. | On |
| **Hidden shadow skipping** | Skips the sun shadows of objects when the whole shadow is out of sight. Only matters if you play with shadows on, including terrain shadows. OpenMW has them off by default. | On |
| **Lighter shadows of lights** | Leaves lamps, candles and other objects with particles out of a shadow map they can't cast into. Regular OpenMW handles all of them for every shadow map. | Always on |
| **Smooth model loading** | Stores models on the graphics card in a different way (vertex buffers). With some graphics drivers, the original way causes stutter whenever new models appear. | On |
| **Faster model drawing** | Lowers the processor time of drawing models (vertex array objects). Worth trying if your processor is what limits your frame rate, for example in busy towns. Only tested with AMD graphics cards so far. [More about it](#should-you-turn-on-faster-model-drawing). | Off |
| **Faster character animation** | Moves the bodies of characters and creatures with the processor's SIMD instructions. Helps most in crowds and on slower processors. | Always on |
| **Shader cache** | Saves compiled shaders to disk, so they load faster the next time you play. Most graphics drivers already do this themselves, so try it only if the game still stutters after loading a save. | Off |
| **Shadow Split Ratio** | A slider in the game's menu for how shadow detail is shared between near and far. | 0.5 (OpenMW's usual value) |
| **Distant actor shadows** | An option in the game's menu for the shadows of far-off people and creatures. Leaving them out raises the frame rate in crowded places. Only matters if you play with actor shadows on, which OpenMW has off by default. | Off (left out) |
| **Smallest distant shadow** | Leaves out the far-off shadows of small objects such as clutter, plants, lamps and crates. Raises the frame rate in crowded places. Only matters if you play with object shadows on, which OpenMW has off by default. | 128 (0 keeps all shadows) |
| **Soft shadows** | A slider in the game's menu that blends the edges of shadows, which hides their blocky look at a low resolution. | 0 (off) |
| **Stable shadows** | An option in the game's menu that makes shadow edges shimmer less while you move and look around. Shadows are less detailed at the same resolution. | On |
| **Distant terrain options** | Two controls in the game's menu that keep far-off hills sharp, instead of switching them to a blurry texture. | 0 and 512 (OpenMW's usual values) |
| **Clustered lighting fix** | Fixes a bug that could make shaders compile again each time the game starts when OpenMW's clustered lighting is on. | Always on |
| **Better data for shaders** | Ambient occlusion and bounce light shaders no longer show shapes behind solid objects that use transparency, such as some clay ovens. | Always on |
| **Performance report** | Writes a small text file without personal details that helps to find out why the game runs badly. [How to use it](#reporting-a-slow-or-stuttering-game). | Off |
| **Shader menu fix** | The F2 menu keeps showing the right settings when a script switches a shader on or off. | Always on |

What you may notice in game
---------------------------

* **Less stutter while exploring.** New buildings and objects should come into view with fewer hitches. In testing, this was the easiest difference to feel.
* **Smoother frame times.** The time between frames stays more even, so movement feels steadier even when the FPS counter shows the same number.
* **Higher FPS in busy outdoor places.** Dense towns such as Tamriel Rebuilt's Old Ebonheart gain the most, because buildings hide so much behind them.
* **Less shader stutter after the first time.** If you use clustered lighting, with or without a shader pack, shaders that were already compiled can be reused the next time you play. New shaders still cause some stutter the first time they are needed.
* **Fewer draw calls.** The game sends less work to the graphics card, which is where much of the FPS gain comes from.

Measured on a walk of about two minutes through a modded Old Ebonheart:

| | Before | After |
|---|---|---|
| Objects drawn per frame, with culling | about 4,200 | about 2,900 (30% fewer) |
| Average FPS, with culling | 80 | 87 (about 9% higher) |
| Stutters longer than 50 ms, with smooth model loading | 13 to 14 | 3 |
| Time per frame spent on character animation | 0.68 ms | 0.27 ms |
| Processor time per frame to work out what to draw, with lighter shadows of lights | 6.0 ms | 5.3 ms |

The first two rows compare OpenMW 0.52.0 RC2 with an early version of this build. The third compares this build with smooth model loading off and on, and the last two each compare two versions on similar walks. These are single walks on one Windows PC with an AMD graphics card, so your results will differ.

In one very crowded view of Tamriel Rebuilt's Narsis, at 4K with post-processing effects, leaving out both the small distant shadows and the shadows of distant people and creatures, as this version does by default, raised the frame rate from 43 to 53-54 FPS. This was measured standing still, with object and actor shadows on.

**Where you may see little or no FPS gain:** indoors, in open country with little to hide things, when your FPS is already at its limit (such as V-Sync), or when the graphics card is held back by something else, such as heavy post-processing effects. The game can also take several seconds longer to start, because it reads every static model first. You can turn that off (see below).

How to change the settings
--------------------------

1. Close the game and open the **OpenMW Launcher**.
2. Go to **Settings > Visuals > Performance**.
3. Tick or untick what you want. Hover over an option to see what it does.
4. Start the game. Changes only apply when the game starts.

If something looks wrong or runs badly, try this:

| Problem | Option to turn off |
|---|---|
| Objects disappear when you should see them | Occlusion Culling |
| Shadows are missing or cut off | Stable Shadows in the game's menu, then Skip Hidden Shadows. For small objects in the distance, set Smallest Distant Shadow to 0 in the game's menu. For people and creatures in the distance, turn on Enable Distant Actor Shadows there |
| Models flicker, look distorted or are missing, or the game runs worse | Faster Model Drawing if you turned it on, then Smooth Model Loading |
| The game takes long to start, especially with many mods | Buildings Hide Objects Behind Them |

To draw everything the way regular OpenMW does, turn off **Occlusion Culling**, **Smooth Model Loading** and **Shader Cache**, then in the game's menu turn off **Stable Shadows**, turn on **Enable Distant Actor Shadows** and set **Smallest Distant Shadow** to 0.

The game's own menu also has a few additions:

* **Shadow Split Ratio**, under **Options > Video > Shadows**. Higher values make nearby shadows sharper and distant ones coarser; lower values spread the detail more evenly. The default is OpenMW's usual 0.5.
* **Enable Distant Actor Shadows**, on the same page. Off by default, which leaves far-off people and creatures out of the farthest shadow map. In two crowded views of Tamriel Rebuilt's Narsis, that raised the frame rate from 41-45 to 46-49 FPS on the test PC. Their shadows appear without fading in as you get closer, and long shadows can be cut off. There is no gain in quiet places or at an FPS limit. Turn it on to keep these shadows, as in regular OpenMW.
* **Smallest Distant Shadow**, on the same page. Objects smaller than this are left out of the farthest shadow map. In two crowded views of Narsis, the default of 128 raised the frame rate from 46-47 to 50-51 and from 54 to 59 FPS on the test PC. Buildings, trees and other large objects keep their shadows. The shadows that are left out appear without fading in as you get closer. There is no gain in open country or at an FPS limit. Set it to 0 to keep all shadows, as in regular OpenMW.
* **Shadow Softness**, on the same page. 1 suits a shadow map resolution of 512 or 1024, and 2 is softer. It gives the graphics card more work, above all at a high screen resolution, and does not soften shadows with shader packs that replace OpenMW's shadow filter.
* **Stable Shadows**, on the same page. On by default. Shadows keep still on the ground while you move, but are less detailed at the same resolution, most of all close to you. Edges can still creep slowly as the sun moves. For more detail, raise the Shadow Map Resolution or turn this off. No measurable cost was found on the test PC. **Turn it off with shader packs that blend between shadow maps (cascade blending):** parts of the shadows go missing at different distances.
* For smoother and calmer shadows at a low resolution, try a Shadow Map Resolution of 1024 with **Shadow Softness** at 1, and leave **Stable Shadows** on. This is meant for OpenMW's own shaders.
* **Distant Terrain Detail** and **Distant Terrain Texture Size**, under **Options > Video > Detail Level**. Far-off terrain switches from its full ground textures to a blurrier pre-made texture; a higher detail level moves that switch further away, and a larger texture size makes the pre-made texture sharper. The defaults are OpenMW's usual 0 and 512; 1 and 1024 keep distant hills noticeably sharper. Both take effect after restarting the game.

<details>
<summary>Changing the settings by hand in <code>settings.cfg</code></summary>

Edit `settings.cfg` while the game and the launcher are closed. On Windows it is in `Documents\My Games\OpenMW`. These are the default values:

```ini
[Camera]
# Occlusion Culling
occlusion culling = true
# Buildings Hide Objects Behind Them
occlusion culling planes = true
# Skip Hidden Shadows
occlusion culling shadow casters = true

[Models]
# Smooth Model Loading
use vertex buffers = true
# Faster Model Drawing
use vertex array objects = false

[Shaders]
# Shader Cache
program cache = false
```

If a section such as `[Camera]` is already in your file, add the lines to it instead of adding the section again.

</details>

Should you turn on Faster Model Drawing?
----------------------------------------

It is off by default because the safest choice for every PC matters more than the last bit of speed. Version moc-9 had it on for everyone, as part of Smooth Model Loading. It ran well on the AMD graphics card used for testing, but one player with an NVIDIA RTX 5070 dropped to 3 to 5 FPS in busy towns until they turned Smooth Model Loading off. Whether this part caused it is not known, and other graphics cards may react in the same way.

**What to expect:** a little less work for the processor in every frame, most of all when many objects are in view. It does not change how the game should look, and it does not reduce stutter; Smooth Model Loading does that on its own. Measured outdoors on a walk of about two minutes through a modded Old Ebonheart:

| Time per frame | Off (default) | On |
|---|---|---|
| Processor time to draw, typical | 6.6 ms | 5.4 ms |
| Processor time to draw, slowest 1% of frames | 9.6 ms | 7.6 ms |
| Graphics card, typical | 10.2 ms | 10.3 ms |
| Frames longer than 33 ms | 0 | 0 |

These are single walks on one Windows PC with an AMD graphics card, limited to 60 FPS by V-Sync. Both held 60 FPS, so there the saving was spare time rather than extra frames.

**Try it if** your processor is what limits your FPS. That is likely if lowering the resolution barely raises the FPS.

**Turn it off again if** the FPS drops, the game stutters more, or models flicker, look distorted or are missing. If that does not help, turn off Smooth Model Loading as well.

If you try it with an NVIDIA or Intel graphics card, a short report on the [issues page](https://github.com/ItsThatNova/openmw-fork-of-horripilation/issues) is welcome, whether it went well or badly.

Some stutter is normal the first time you play after installing a new version, with either setting, while the graphics driver prepares its shaders.

Reporting a slow or stuttering game
-----------------------------------

1. In the game, turn on **Options > Preferences > Performance Report**. It takes effect straight away.
2. Play for a few minutes, including the place where it runs badly. Stand still there for about 20 seconds.
3. Quit the game and attach `performance-report.txt` to a post on the [issues page](https://github.com/ItsThatNova/openmw-fork-of-horripilation/issues). It is in the same folder as `openmw.log`; on Windows that is `Documents\My Games\OpenMW`. Copy it before starting the game again, because the next start replaces it while the option is on.

The report is a short text file, and the game never sends it anywhere by itself. It contains the version of the game, the graphics card and driver, the number of processor threads and content files, the settings that affect performance, whether the player was indoors, outdoors or in a menu, frame times, the longest hitches, and pauses such as loading. It has no user name, folder paths, mod names, saves or character details. `openmw.log` does have folder paths, which can include your Windows user name.

Good to know
------------

* **Tested on:** Windows with an AMD graphics card. Not tested by the developer on NVIDIA or Intel graphics cards, Linux or macOS. One player with an NVIDIA card had very low FPS in version moc-9 until they turned off **Smooth Model Loading**, so try that if the game runs badly.
* **Automated tests:** the code is checked with OpenMW's own test suite, plus added tests for character skinning, stable shadows and the performance report. These cover the engine's inner workings, not how the game looks or performs. See [BUILDING.md](BUILDING.md#running-the-tests).
* **ARM processors**, such as Apple Silicon, cannot use occlusion culling or hidden shadow skipping. The game is meant to run without them there.
* Very rarely, an object seen only through a very narrow gap can disappear.
* **Building it yourself:** see [BUILDING.md](BUILDING.md).

[FORK-NOTES.md](FORK-NOTES.md) has the technical details, the full list of changes, known limits, credits and licenses. Occlusion culling is based on work by kartoffels123 and uses Intel's Masked Software Occlusion Culling library.

The rest of this page is the original OpenMW readme.

---

OpenMW
======

OpenMW is an open-source open-world RPG game engine that supports playing Morrowind by Bethesda Softworks. You need to own the game for OpenMW to play Morrowind.

OpenMW also comes with OpenMW-CS, a replacement for Bethesda's Construction Set.

* Version: 0.52.0
* License: GPLv3 (see [LICENSE](https://gitlab.com/OpenMW/openmw/-/raw/master/LICENSE) for more information)
* Website: https://www.openmw.org
* IRC: [#openmw on irc.libera.chat](https://web.libera.chat/#openmw)
* Discord: [official server](https://discord.com/servers/openmw-260439894298460160)
* Matrix #openmw-space:openmw.org
* _Note_: IRC, Discord, and Matrix are bridged to each other.

Font Licenses:
* DejaVuLGCSansMono.ttf: custom (see [files/data/fonts/DejaVuFontLicense.txt](https://gitlab.com/OpenMW/openmw/-/raw/master/files/data/fonts/DejaVuFontLicense.txt) for more information)
* DemonicLetters.ttf: SIL Open Font License (see [files/data/fonts/DemonicLettersFontLicense.txt](https://gitlab.com/OpenMW/openmw/-/raw/master/files/data/fonts/DemonicLettersFontLicense.txt) for more information)
* MysticCards.ttf: SIL Open Font License (see [files/data/fonts/MysticCardsFontLicense.txt](https://gitlab.com/OpenMW/openmw/-/raw/master/files/data/fonts/MysticCardsFontLicense.txt) for more information)

Current Status
--------------

The main quests in Morrowind, Tribunal and Bloodmoon are all completable. Some issues with side quests are to be expected (but rare). Check the [bug tracker](https://gitlab.com/OpenMW/openmw/-/issues/?milestone_title=openmw-1.0) for a list of issues we need to resolve before the "1.0" release. Even before the "1.0" release, however, OpenMW boasts some new [features](https://wiki.openmw.org/index.php?title=Features), such as improved graphics and user interfaces.

Pre-existing modifications created for the original Morrowind engine can be hit-and-miss. The OpenMW script compiler performs more thorough error-checking than Morrowind does, meaning that a mod created for Morrowind may not necessarily run in OpenMW. Some mods also rely on quirky behaviour or engine bugs in order to work. We are considering such compatibility issues on a case-by-case basis - in some cases adding a workaround to OpenMW may be feasible, in other cases fixing the mod will be the only option. If you know of any mods that work or don't work, feel free to add them to the [Mod status](https://wiki.openmw.org/index.php?title=Mod_status) wiki page.

Platform Support
------------------

The officially supported platforms at this time are:

- Windows 10 or later
- macOS 14.8 or later
- Linux

We do not support 32-bit platforms.

We welcome efforts to add more supported platforms!

Getting Started
---------------

* [Installation instructions](https://openmw.readthedocs.io/en/latest/manuals/installation/index.html)
* [Build from source](https://wiki.openmw.org/index.php?title=Development_Environment_Setup)
* [Report a bug](https://gitlab.com/OpenMW/openmw/issues) - read the [guidelines](https://wiki.openmw.org/index.php?title=Bug_Reporting_Guidelines) before submitting your first bug!
* [Known issues](https://gitlab.com/OpenMW/openmw/issues?label_name%5B%5D=Bug)

Contributing
---------

Not sure what to do with all your free time? OpenMW is always looking for new contributions. [See here for how to contribute.](./CONTRIBUTING.md)

The data path
-------------

The data path tells OpenMW where to find your Morrowind files. If you run the launcher, OpenMW should be able to pick up the location of these files on its own, if both Morrowind and OpenMW are installed properly (installing Morrowind under WINE is considered a proper install).

Command line options
--------------------

    Syntax: openmw <options>
    Allowed options:
      --config arg                          additional config directories
      --replace arg                         settings where the values from the
                                            current source should replace those
                                            from lower-priority sources instead of
                                            being appended
      --user-data arg                       set user data directory (used for
                                            saves, screenshots, etc)
      --resources arg (=resources)          set resources directory
      --help                                print help message
      --version                             print version information and quit
      --data arg (=data)                    set data directories (later directories
                                            have higher priority)
      --data-local arg                      set local data directory (highest
                                            priority)
      --fallback-archive arg (=fallback-archive)
                                            set fallback BSA archives (later
                                            archives have higher priority)
      --start arg                           set initial cell
      --content arg                         content file(s): esm/esp, or
                                            omwgame/omwaddon/omwscripts
      --groundcover arg                     groundcover content file(s): esm/esp,
                                            or omwgame/omwaddon
      --no-sound [=arg(=1)] (=0)            disable all sounds
      --script-all [=arg(=1)] (=0)          compile all scripts (excluding dialogue
                                            scripts) at startup
      --script-all-dialogue [=arg(=1)] (=0) compile all dialogue scripts at startup
      --script-console [=arg(=1)] (=0)      enable console-only script
                                            functionality
      --script-run arg                      select a file containing a list of
                                            console commands that is executed on
                                            startup
      --script-warn [=arg(=1)] (=1)         handling of warnings when compiling
                                            scripts
                                            0 - ignore warnings
                                            1 - show warnings but consider script as
                                            correctly compiled anyway
                                            2 - treat warnings as errors
      --load-savegame arg                   load a save game file on game startup
                                            (specify an absolute filename or a
                                            filename relative to the current
                                            working directory)
      --skip-menu [=arg(=1)] (=0)           skip main menu on game startup
      --new-game [=arg(=1)] (=0)            run new game sequence (ignored if
                                            skip-menu=0)
      --encoding arg (=win1252)             Character encoding used in OpenMW game
                                            messages:

                                            win1250 - Central and Eastern European
                                            such as Polish, Czech, Slovak,
                                            Hungarian, Slovene, Bosnian, Croatian,
                                            Serbian (Latin script), Romanian and
                                            Albanian languages

                                            win1251 - Cyrillic alphabet such as
                                            Russian, Bulgarian, Serbian Cyrillic
                                            and other languages

                                            win1252 - Western European (Latin)
                                            alphabet, used by default
      --fallback arg                        fallback values
      --no-grab [=arg(=1)] (=0)             Don't grab mouse cursor
      --export-fonts [=arg(=1)] (=0)        Export Morrowind .fnt fonts to PNG
                                            image and XML file in current directory
      --activate-dist arg (=-1)             activation distance override
      --random-seed arg (=<impl defined>)   seed value for random number generator
