#Requires -Version 7
<#
.SYNOPSIS
    Collects the license of every third-party component in an installed Windows build.

.DESCRIPTION
    Run after "cmake --install" (see BUILDING.md). Writes <Package>\licenses\third-party\, with one
    file per component and an index, THIRD-PARTY-NOTICES.txt:
    - vcpkg ports that own a packaged DLL or a library on an application's Release link line;
    - Qt (the aqt install carries no license files: the LGPL-3.0 text comes from CMake's copy, and
      the notices of components bundled inside Qt from the Qt sources given with -QtSource);
    - libraries CMake fetched and built in statically;
    - code and data bundled in the OpenMW source tree.
    Fails if a packaged DLL has no known owner, so a new dependency cannot slip in without a notice.
#>
[CmdletBinding()]
param(
    # Installed package folder.
    [Parameter(Mandatory)][string]$Package,
    # Build folder the package was installed from (its Release link lines name the static libraries).
    [Parameter(Mandatory)][string]$BuildDir,
    # OpenMW source tree the build was configured from.
    [Parameter(Mandatory)][string]$Source,
    # vcpkg dependency bundle downloaded by CI/before_script.msvc.sh (deps\vcpkg-x64-windows-...).
    [Parameter(Mandatory)][string]$VcpkgRoot,
    # Libraries CMake fetched into the build (recastnavigation, sqlite3, yaml-cpp), normally
    # <build folder>\extern\fetched.
    [Parameter(Mandatory)][string]$Fetched,
    # Extracted Qt sources of the packaged version (folders such as qtbase and qtsvg, from
    # https://download.qt.io/archive/qt/). Used for the notices of components bundled in Qt.
    [string]$QtSource,
    # GNU LGPL version 3 text; by default CMake's own copy is used.
    [string]$LgplText
)
$ErrorActionPreference = 'Stop'

$out = New-Item -ItemType Directory -Force -Path (Join-Path $Package 'licenses\third-party')
$installed = Join-Path $VcpkgRoot 'installed'
$share = Join-Path $installed 'x64-windows\share'

# File name -> vcpkg port, from the install lists.
$owner = @{}
foreach ($list in Get-ChildItem -LiteralPath (Join-Path $installed 'vcpkg\info') -Filter *.list) {
    $port = ($list.BaseName -split '_')[0]
    foreach ($line in Get-Content -LiteralPath $list.FullName) {
        if ($line -match '\.(dll|lib)$') { $owner[[IO.Path]::GetFileName($line).ToLowerInvariant()] = $port }
    }
}

$ports = [Collections.Generic.SortedSet[string]]::new()
$qtFiles = [Collections.Generic.List[string]]::new()
foreach ($dll in Get-ChildItem -LiteralPath $Package -Recurse -Filter *.dll -File) {
    $file = $dll.Name.ToLowerInvariant()
    if ($owner.ContainsKey($file)) { [void]$ports.Add($owner[$file]) }
    elseif ($file -match '^(qt6\w+|qwindows|qwindowsvistastyle|qmodernwindowsstyle|qsvg|qsvgicon)\.dll$') { $qtFiles.Add($dll.Name) }
    else { throw "No license source known for packaged $($dll.FullName)" }
}
$releaseBlock = [regex]::Escape("<ItemDefinitionGroup Condition=`"'`$(Configuration)|`$(Platform)'=='Release|x64'`">") + '(.*?)</ItemDefinitionGroup>'
foreach ($project in Get-ChildItem -LiteralPath (Join-Path $BuildDir 'apps') -Recurse -Filter *.vcxproj -File) {
    $text = Get-Content -LiteralPath $project.FullName -Raw
    foreach ($block in [regex]::Matches($text, $releaseBlock, 'Singleline')) {
        foreach ($deps in [regex]::Matches($block.Groups[1].Value, '<AdditionalDependencies>(.*?)</AdditionalDependencies>', 'Singleline')) {
            foreach ($item in $deps.Groups[1].Value -split ';') {
                $file = [IO.Path]::GetFileName($item.Trim()).ToLowerInvariant()
                if ($file -and $owner.ContainsKey($file)) { [void]$ports.Add($owner[$file]) }
            }
        }
    }
}

$index = [Text.StringBuilder]::new()
[void]$index.AppendLine('Third-party software in this package')
[void]$index.AppendLine('=====================================')
[void]$index.AppendLine('')
[void]$index.AppendLine('OpenMW itself is licensed under GPL-3.0 (share\doc\OpenMW\LICENSE.txt). Intel Masked Occlusion')
[void]$index.AppendLine('Culling is licensed under Apache-2.0 (share\doc\OpenMW\Intel-MaskedOcclusionCulling-LICENSE.txt).')
[void]$index.AppendLine('The components below keep their own licenses; each file in this folder holds the full text.')
[void]$index.AppendLine('Libraries are dynamically linked unless marked "static". Source locations are where the')
[void]$index.AppendLine('dependency bundle obtained each component; where a release offers a third-party source')
[void]$index.AppendLine('archive, it holds the source of the LGPL components as built.')
[void]$index.AppendLine('')

foreach ($port in $ports) {
    $copyright = Join-Path $share "$port\copyright"
    if (-not (Test-Path -LiteralPath $copyright -PathType Leaf)) { throw "vcpkg port $port has no copyright file" }
    $version = '?'; $origin = '?'
    $spdx = Join-Path $share "$port\vcpkg.spdx.json"
    if (Test-Path -LiteralPath $spdx -PathType Leaf) {
        $packages = (Get-Content -LiteralPath $spdx -Raw | ConvertFrom-Json).packages
        $version = $packages[0].versionInfo
        $upstream = $packages | Where-Object { $_.downloadLocation -notin 'NONE', 'NOASSERTION' -and $_.downloadLocation -notmatch 'Microsoft/vcpkg' } | Select-Object -First 1
        if ($upstream) { $origin = $upstream.downloadLocation -replace '^git\+', '' }
        # Some ports record their tag with an unexpanded placeholder (freetype: VER-${VERSION_HYPHEN}).
        $origin = $origin.Replace('${VERSION_HYPHEN}', (($version -split '#')[0] -replace '\.', '-')) -replace '(?<!:)//', '/'
        if ($origin -match '\$\{') { throw "Unexpanded placeholder in the source location of $port`: $origin" }
    }
    $isStatic = -not (Get-ChildItem -LiteralPath $Package -Recurse -Filter *.dll -File | Where-Object { $owner[$_.Name.ToLowerInvariant()] -eq $port })
    Copy-Item -LiteralPath $copyright -Destination (Join-Path $out "$port.txt")
    [void]$index.AppendLine(("{0,-24} {1,-14} {2}{3}" -f $port, $version, $origin, $(if ($isStatic) { '  (static)' } else { '' })))
}

if ($qtFiles.Count) {
    $qtVersion = '6.6.3'
    if (-not $LgplText) {
        $cmake = (Get-Command cmake -ErrorAction Stop).Source
        $LgplText = Get-ChildItem -Path (Join-Path (Split-Path (Split-Path $cmake)) 'share\cmake-*\Licenses\LGPLv3.txt') |
            Select-Object -First 1 -ExpandProperty FullName
        if (-not $LgplText) { throw 'No LGPL-3.0 text found next to CMake; pass -LgplText' }
    }
    $first = Get-Content -LiteralPath $LgplText -TotalCount 2
    if (($first -join ' ') -notmatch 'GNU LESSER GENERAL PUBLIC LICENSE\s+Version 3, 29 June 2007') { throw "Unexpected LGPL text in $LgplText" }
    @(
        "Qt $qtVersion (The Qt Company Ltd and other contributors)"
        ''
        "Used here, unmodified and dynamically linked: $(($qtFiles | Sort-Object) -join ', ')."
        'Qt is used under the GNU Lesser General Public License version 3 (text below); the GNU General'
        'Public License version 3 it builds on is in share\doc\OpenMW\LICENSE.txt. You may replace these'
        "DLLs with your own build of Qt $qtVersion."
        "Source: https://download.qt.io/archive/qt/6.6/$qtVersion/ (also https://code.qt.io, tag v$qtVersion)."
        'Qt contains third-party components under their own licenses; their notices are in'
        'qt-third-party.txt.'
        ''
        '--------------------------------------------------------------------------------'
        ''
    ) + (Get-Content -LiteralPath $LgplText) | Set-Content -LiteralPath (Join-Path $out 'qt.txt') -Encoding utf8
    [void]$index.AppendLine(("{0,-24} {1,-14} {2}" -f 'qt', $qtVersion, "https://download.qt.io/archive/qt/6.6/$qtVersion/"))

    # Notices of components bundled inside Qt, from qt_attribution.json in each module's sources.
    if (-not $QtSource) { throw 'Qt DLLs are packaged: pass -QtSource with the extracted Qt sources' }
    $notice = [Text.StringBuilder]::new()
    [void]$notice.AppendLine("Third-party components bundled in Qt $qtVersion")
    [void]$notice.AppendLine('')
    [void]$notice.AppendLine("Collected from the qt_attribution.json files of the Qt $qtVersion modules listed below, with")
    [void]$notice.AppendLine('the license files they name. Some components are only used on other platforms or by')
    [void]$notice.AppendLine('modules not shipped here; they are listed so that nothing is missed.')
    $count = 0
    foreach ($module in Get-ChildItem -LiteralPath $QtSource -Directory | Sort-Object Name) {
        foreach ($attribution in Get-ChildItem -LiteralPath $module.FullName -Recurse -Filter qt_attribution.json -File |
            Where-Object { $_.FullName -notmatch '\\(tests|examples)\\' } | Sort-Object FullName) {
            $entries = Get-Content -LiteralPath $attribution.FullName -Raw | ConvertFrom-Json
            foreach ($entry in @($entries)) {
                if ($entry.QtUsage -match '^Used in (Qt )?(tests|examples)') { continue }
                $count++
                [void]$notice.AppendLine('')
                [void]$notice.AppendLine('================================================================================')
                [void]$notice.AppendLine("$($entry.Name)$(if ($entry.Version) { " $($entry.Version)" })  ($($module.Name), $($attribution.Directory.FullName.Substring($module.FullName.Length + 1)))")
                if ($entry.QtUsage) { [void]$notice.AppendLine("Usage: $($entry.QtUsage)") }
                if ($entry.License) { [void]$notice.AppendLine("License: $($entry.License)") }
                foreach ($line in @($entry.Copyright)) { if ($line) { [void]$notice.AppendLine($line) } }
                $licenseFiles = @($entry.LicenseFile) + @($entry.LicenseFiles) | Where-Object { $_ }
                foreach ($file in $licenseFiles) {
                    $path = Join-Path $attribution.Directory.FullName $file
                    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { throw "Missing Qt license file $path" }
                    [void]$notice.AppendLine('')
                    [void]$notice.AppendLine((Get-Content -LiteralPath $path -Raw).TrimEnd())
                }
            }
        }
    }
    if ($count -eq 0) { throw "No qt_attribution.json entries under $QtSource" }
    $notice.ToString() | Set-Content -LiteralPath (Join-Path $out 'qt-third-party.txt') -Encoding utf8
    [void]$index.AppendLine(("{0,-24} {1}" -f '  bundled in Qt', "$count components, see qt-third-party.txt"))
}

[void]$index.AppendLine('')
[void]$index.AppendLine('Built from source with OpenMW (static):')
$fetchedNotices = @(
    @{ Name = 'recastnavigation'; File = 'recastnavigation\License.txt'; Note = 'zlib license' }
    @{ Name = 'yaml-cpp'; File = 'yaml-cpp\LICENSE'; Note = 'MIT license' }
)
foreach ($item in $fetchedNotices) {
    $path = Join-Path $Fetched $item.File
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { throw "Missing fetched license $path" }
    Copy-Item -LiteralPath $path -Destination (Join-Path $out "$($item.Name).txt")
    [void]$index.AppendLine(("{0,-24} {1}" -f $item.Name, $item.Note))
}
if (-not (Test-Path -LiteralPath (Join-Path $Fetched 'sqlite3\sqlite3.c') -PathType Leaf)) { throw 'Missing fetched sqlite3 source' }
[void]$index.AppendLine(("{0,-24} {1}" -f 'sqlite3', 'public domain (https://www.sqlite.org/copyright.html); no notice required'))

[void]$index.AppendLine('')
[void]$index.AppendLine('Bundled in the OpenMW source:')
# License text is the leading comment of one file of each; the first line checks it is still there.
$externNotices = @(
    @{ Name = 'Base64'; File = 'extern\Base64\Base64.h'; From = 4; To = 26; Expect = 'The MIT License' }
    @{ Name = 'oics'; File = 'extern\oics\ICSChannel.cpp'; From = 1; To = 25; Expect = 'Copyright (c) 2011 Alberto G. Salguero' }
    @{ Name = 'sol3'; File = 'extern\sol3\sol\abort.hpp'; From = 3; To = 22; Expect = 'The MIT License' }
    @{ Name = 'smhasher'; File = 'extern\smhasher\MurmurHash3.cpp'; From = 2; To = 3; Expect = 'MurmurHash3 was written by Austin Appleby' }
)
foreach ($item in $externNotices) {
    $lines = Get-Content -LiteralPath (Join-Path $Source $item.File)
    $block = $lines[($item.From - 1)..($item.To - 1)]
    if (($block -join "`n") -notmatch [regex]::Escape($item.Expect)) { throw "License header moved in $($item.File)" }
    @("$($item.Name), from $($item.File -replace '\\', '/') in the OpenMW source", '') + $block |
        Set-Content -LiteralPath (Join-Path $out "$($item.Name).txt") -Encoding utf8
    [void]$index.AppendLine(("{0,-24} {1}" -f $item.Name, $(if ($item.Name -eq 'smhasher') { 'public domain' } else { 'MIT license' })))
}
Copy-Item -LiteralPath (Join-Path $Source 'extern\osg-ffmpeg-videoplayer\License.txt') -Destination (Join-Path $out 'osg-ffmpeg-videoplayer.txt')
[void]$index.AppendLine(("{0,-24} {1}" -f 'osg-ffmpeg-videoplayer', 'see osg-ffmpeg-videoplayer.txt'))
[void]$index.AppendLine(("{0,-24} {1}" -f 'osgQt', 'adapted from the osgQt project, OpenSceneGraph Public License (text in openmw-osg.txt)'))

# gamecontrollerdb.txt: SDL_GameControllerDB, zlib license. The data file names its source in its
# first lines; the license below is that project's LICENSE file.
$controllerDb = Join-Path $Source 'files\gamecontrollerdb.txt'
if (((Get-Content -LiteralPath $controllerDb -TotalCount 2) -join ' ') -notmatch 'SDL_GameControllerDB') { throw "Unexpected header in $controllerDb" }
@'
SDL_GameControllerDB (https://github.com/mdqinc/SDL_GameControllerDB), shipped as gamecontrollerdb.txt

Copyright (C) 1997-2025 Sam Lantinga <slouken@libsdl.org>

This software is provided 'as-is', without any express or implied
warranty.  In no event will the authors be held liable for any damages
arising from the use of this software.

Permission is granted to anyone to use this software for any purpose,
including commercial applications, and to alter it and redistribute it
freely, subject to the following restrictions:

1. The origin of this software must not be misrepresented; you must not
   claim that you wrote the original software. If you use this software
   in a product, an acknowledgment in the product documentation would be
   appreciated but is not required.
2. Altered source versions must be plainly marked as such, and must not be
   misrepresented as being the original software.
3. This notice may not be removed or altered from any source distribution.
'@ | Set-Content -LiteralPath (Join-Path $out 'sdl-gamecontrollerdb.txt') -Encoding utf8
[void]$index.AppendLine(("{0,-24} {1}" -f 'SDL_GameControllerDB', 'zlib license (gamecontrollerdb.txt), see sdl-gamecontrollerdb.txt'))

$index.ToString() | Set-Content -LiteralPath (Join-Path $out 'THIRD-PARTY-NOTICES.txt') -Encoding utf8
Write-Output "Third-party notices: $($ports.Count) vcpkg ports, Qt $(if ($qtFiles.Count) { 'yes' } else { 'no' }), written to $out"
