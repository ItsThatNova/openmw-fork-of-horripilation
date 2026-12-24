Building the Fork of Horripilation Edition on Windows
=====================================================

This fork builds the same way as OpenMW 0.52.0 (tag `openmw-0.52.0`, dated 21 December 2026).
The steps below use OpenMW's own Windows build script, `CI/before_script.msvc.sh`, which downloads
ready-made dependencies and sets up a Visual Studio build.

Only Windows x86-64 with Visual Studio 2022 has been built and tested. For other systems, see
[OpenMW's build instructions](https://wiki.openmw.org/index.php?title=Development_Environment_Setup)
and the *Platforms* section of [FORK-NOTES.md](FORK-NOTES.md).

What you need
-------------

* Windows 10 or 11, 64-bit.
* **Visual Studio 2022** (Community or Build Tools) with the *Desktop development with C++*
  workload, which includes the MSVC x64 compiler and a Windows SDK.
* **CMake** 3.16 or newer.
* **Git for Windows**, which includes Git Bash. The build script is a Bash script.
* **7-Zip**, with `7z` on the `PATH`. The script uses it to unpack the dependencies.
* About 15 GB of free disk space and an internet connection for the first run.

Steps
-----

1. **Get the source** into a folder whose path has **no spaces**, because the build script refuses
   to run from such a path. In Git Bash:

   ```bash
   git clone https://github.com/ItsThatNova/openmw-fork-of-horripilation.git /c/openmw-fork-of-horripilation
   cd /c/openmw-fork-of-horripilation
   ```

   To build a particular release, check out the tag named on its release page, with
   `git checkout <tag>`.

2. **Download the dependencies and configure** (still in Git Bash, from the source folder):

   ```bash
   bash CI/before_script.msvc.sh -c Release -p Win64 -v 2022
   ```

   This downloads OpenMW's prebuilt dependency bundle and Qt (versions in
   `CI/deps_versions.msvc.sh`), creates the build folder `MSVC2022_64` and copies the needed DLLs
   into it. It can take a while the first time.

3. **Optional: match the published builds.** OpenMW's script turns on link-time optimisation
   (LTO). The published builds of this fork were made with it off, which links much faster:

   ```bash
   cmake MSVC2022_64 -DOPENMW_LTO_BUILD=OFF
   ```

4. **Build:**

   ```bash
   cmake --build MSVC2022_64 --config Release
   ```

   You can also open `MSVC2022_64/OpenMW.sln` in Visual Studio and build the *Release*
   configuration there.

5. **Make a folder you can play from:**

   ```bash
   cmake --install MSVC2022_64 --config Release --prefix /c/openmw-fork-of-horripilation-build
   ```

   This copies the programs, DLLs, resources and the license files (`share/doc/OpenMW`) into that
   folder. Start `openmw-launcher.exe` from there.

   The programs also run straight from `MSVC2022_64/Release`.

6. **Optional: collect the third-party licenses**, as the published packages do. In PowerShell 7,
   from the source folder, with Qt's sources for the bundled-component notices unpacked into a
   folder (for example `qtbase` and `qtsvg` from
   [download.qt.io](https://download.qt.io/archive/qt/6.6/6.6.3/submodules/)):

   ```powershell
   pwsh CI/collect-third-party-notices.ps1 -Package C:\openmw-fork-of-horripilation-build -BuildDir MSVC2022_64 `
       -Source . -VcpkgRoot deps\vcpkg-x64-windows-2022-2026-11-05 -Fetched MSVC2022_64\extern\fetched `
       -QtSource <folder with qtbase and qtsvg>
   ```

   This writes `licenses\third-party`, with the license of every library in the folder and an
   index, `THIRD-PARTY-NOTICES.txt`. It stops with an error if a DLL has no known license.

Occlusion culling
-----------------

Nothing extra is needed. The CMake option `OPENMW_USE_MOC` is turned on automatically for x86-64
builds and builds Intel's library from `extern/maskedoc`. To build without it, add
`-DOPENMW_USE_MOC=OFF` when configuring. The game then runs as regular OpenMW does, with the
occlusion settings having no effect.

Running the tests
-----------------

Optional, and only useful when changing the code. OpenMW comes with a suite of automated tests for
the code its programs share: loading game data and settings, Lua scripting, pathfinding and more.
This fork adds tests for character skinning and the performance report to it. They use
[GoogleTest](https://github.com/google/googletest) and need no Morrowind files.

After steps 1 and 2, in Git Bash from the source folder:

```bash
cmake MSVC2022_64 -DBUILD_COMPONENTS_TESTS=ON
cmake --build MSVC2022_64 --config Release --target components-tests
MSVC2022_64/Release/components-tests.exe
```

The first command downloads GoogleTest and a small example game file from OpenMW, and checks both
against fixed checksums. The last lines of the output say how many tests passed and name any that
failed. To run only the skinning tests, add `--gtest_filter='SkinningTest.*'`.

The tests do not check how the game looks or how fast it runs, and occlusion culling, shadow culling
and the shader cache have no tests of their own. Those need checking in the game.

Last full run: all 1,653 tests passed on 24 December 2026, on Windows x64 (commit `3c2eea8b94`).

How the published builds were made
----------------------------------

| | |
|---|---|
| Source | The tagged commit named in the package's `BUILD-INFO.txt` |
| Compiler | Visual Studio 2022 Build Tools 17.14 (MSVC 19.44), x64 |
| Dependencies | OpenMW's Windows bundle `2026-11-05` and Qt 6.6.3, as listed in `CI/deps_versions.msvc.sh` |
| Configuration | Release, LTO off, multi-process compilation on, all other options at their defaults. The compiler option `/d1trimfile` removes the build machine's folder names from file paths recorded in the programs; it does not change how they run. It was passed through the `CL` environment variable |
| Packaging | `cmake --install` (step 5), then `CI/collect-third-party-notices.ps1` (step 6), then a `BUILD-INFO.txt` text file recording the commit, compiler and dependency bundle, zipped |

Each release also offers a third-party source archive. It holds the source code of the LGPL
libraries in the package (FFmpeg, OpenAL Soft, libiconv and OpenMW's fork of OpenSceneGraph),
together with the build recipes and patches the dependency bundle applied to them.
