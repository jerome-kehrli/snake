# =============================================================================
#
#  Snake - Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
#
#  One click build for Windows 10 / 11 (64 bit). Usually started through
#  build_windows.bat at the root of the project.
#
#  What it does:
#    1. looks for a C++ compiler (Visual Studio 2019 / 2022 / 2026 or Build
#       Tools, or else MinGW-w64 / MSYS2) and for CMake,
#    2. tells exactly what to install when something is missing, and offers to
#       install it with winget,
#    3. configures and builds the game (GLFW, glm and miniaudio are downloaded by CMake
#       on the first build, so an internet connection is needed once),
#    4. runs the unit, OpenGL and integration tests (CTest, JUnit reports in
#       build\reports), makes the .zip package (CPack) and copies snake.exe and
#       the package to the dist\ folder.
#
#  Compatible with Windows PowerShell 5.1 (built into Windows) and PowerShell 7.
# =============================================================================

[CmdletBinding()]
param(
    [switch]$Run,          # launch the game after the build without asking
    [switch]$NoRun,        # never ask to launch the game
    [switch]$Clean,        # delete the build folder first
    [switch]$DebugBuild,   # Debug instead of Release
    [switch]$SkipTests,    # do not build nor run the tests
    [switch]$MinGW,        # prefer MinGW-w64 over Visual Studio
    [switch]$Help
)

$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot
$Config = 'Release'
if ($DebugBuild) { $Config = 'Debug' }

function Write-Step($text)  { Write-Host ""; Write-Host "==> $text" -ForegroundColor Cyan }
function Write-Ok($text)    { Write-Host "    $text" -ForegroundColor Green }
function Write-Info($text)  { Write-Host "    $text" }
function Write-Warn2($text) { Write-Host "    $text" -ForegroundColor Yellow }
function Fail($text) {
    Write-Host ""
    Write-Host "ERROR: $text" -ForegroundColor Red
    exit 1
}

if ($Help) {
    Write-Host @"
Snake - Windows build

  build_windows.bat [-Run] [-NoRun] [-Clean] [-DebugBuild] [-SkipTests] [-MinGW]

  -Run         launch the game after the build without asking
  -NoRun       do not offer to launch the game
  -Clean       delete the build folder and build again from scratch
  -DebugBuild  build the Debug configuration
  -SkipTests   do not build nor run the tests
  -MinGW       use MinGW-w64 even when Visual Studio is installed

The game ends up in dist\snake.exe (no DLL needed; dist\mesa is the OpenGL
fallback for computers whose graphics driver has no OpenGL 3.3).
"@
    exit 0
}

Write-Host ""
Write-Host "  Snake - Windows build" -ForegroundColor White
Write-Host "  ---------------------"

# -----------------------------------------------------------------------------
# 1. Look for the tools
# -----------------------------------------------------------------------------
Write-Step "Looking for the build tools"

if (-not [Environment]::Is64BitOperatingSystem) {
    Fail "A 64 bit Windows is required."
}

function Get-CMakeVersion($exe) {
    try {
        $out = & $exe --version 2>$null | Select-Object -First 1
        if ($out -match '(\d+)\.(\d+)\.(\d+)') {
            return [version]("{0}.{1}.{2}" -f $Matches[1], $Matches[2], $Matches[3])
        }
    } catch { }
    return $null
}

# --- Visual Studio (any edition, or the Build Tools) with the C++ workload ---
$vs = $null
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if ((-not $MinGW) -and (Test-Path $vswhere)) {
    $json = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 `
                       -format json -utf8 2>$null
    if ($json) {
        # vswhere prints a JSON array over several lines: join them first.
        $found = @(($json -join "`n") | ConvertFrom-Json)
        if ($found.Count -gt 0) { $vs = $found[0] }
    }
}

# --- MinGW-w64 (MSYS2, w64devkit, WinLibs...) ---
$gxx = Get-Command g++.exe -ErrorAction SilentlyContinue
$ninja = Get-Command ninja.exe -ErrorAction SilentlyContinue
$mingwMake = Get-Command mingw32-make.exe -ErrorAction SilentlyContinue

# --- CMake: prefer the copy shipped with Visual Studio (it always knows the
#     matching generator), otherwise the one on the PATH ---
$cmake = $null
if ($vs) {
    $bundled = Join-Path $vs.installationPath 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
    if (Test-Path $bundled) { $cmake = $bundled }
}
if (-not $cmake) {
    $c = Get-Command cmake.exe -ErrorAction SilentlyContinue
    if ($c) { $cmake = $c.Source }
}
if (-not $cmake) {
    $default = Join-Path $env:ProgramFiles 'CMake\bin\cmake.exe'
    if (Test-Path $default) { $cmake = $default }
}

$cmakeVersion = $null
if ($cmake) { $cmakeVersion = Get-CMakeVersion $cmake }

# --- report ---
$haveCompiler = $false
if ($vs) {
    Write-Ok ("Visual Studio : {0} ({1})" -f $vs.displayName, $vs.installationVersion)
    $haveCompiler = $true
} elseif ($gxx -and ($ninja -or $mingwMake)) {
    Write-Ok ("MinGW-w64     : {0}" -f $gxx.Source)
    $haveCompiler = $true
} else {
    Write-Warn2 "C++ compiler  : not found"
}
if ($cmakeVersion -and $cmakeVersion -ge [version]'3.21.0') {
    Write-Ok ("CMake         : {0} ({1})" -f $cmakeVersion, $cmake)
} elseif ($cmakeVersion) {
    Write-Warn2 ("CMake         : {0} is too old, 3.21 or newer is needed" -f $cmakeVersion)
    $cmake = $null
} else {
    Write-Warn2 "CMake         : not found"
    $cmake = $null
}

# -----------------------------------------------------------------------------
# 2. Explain (and offer to install) what is missing
# -----------------------------------------------------------------------------
if (-not $haveCompiler -or -not $cmake) {
    Write-Step "Some software is missing"
    Write-Host ""
    Write-Host "  The build needs:" -ForegroundColor White
    if (-not $haveCompiler) {
        Write-Host "   * Visual Studio 2022 Build Tools with the 'Desktop development with C++' workload"
        Write-Host "     (free, about 3 GB). Any Visual Studio 2019, 2022 or 2026 edition with that"
        Write-Host "     workload also works. https://visualstudio.microsoft.com/downloads/"
        Write-Host "     Command line:"
        Write-Host "       winget install --id Microsoft.VisualStudio.2022.BuildTools -e --override ""--wait --passive --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended""" -ForegroundColor Gray
    }
    if (-not $cmake) {
        Write-Host "   * CMake 3.21 or newer (also included in the Visual Studio C++ workload above)."
        Write-Host "     https://cmake.org/download/"
        Write-Host "     Command line:"
        Write-Host "       winget install --id Kitware.CMake -e" -ForegroundColor Gray
    }
    Write-Host ""
    Write-Host "  An internet connection is also needed for the first build (CMake downloads GLFW, glm and miniaudio)."
    Write-Host ""

    $winget = Get-Command winget.exe -ErrorAction SilentlyContinue
    if ($winget) {
        $answer = Read-Host "  Install the missing software now with winget? [y/N]"
        if ($answer -match '^[yY]') {
            if (-not $haveCompiler) {
                Write-Step "Installing Visual Studio 2022 Build Tools (this takes a while)"
                & winget install --id Microsoft.VisualStudio.2022.BuildTools -e --accept-package-agreements --accept-source-agreements `
                    --override "--wait --passive --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended"
                if ($LASTEXITCODE -ne 0) { Fail "The installation of the Build Tools failed (winget exit code $LASTEXITCODE)." }
            }
            if (-not $cmake -and $haveCompiler) {
                Write-Step "Installing CMake"
                & winget install --id Kitware.CMake -e --accept-package-agreements --accept-source-agreements
                if ($LASTEXITCODE -ne 0) { Fail "The installation of CMake failed (winget exit code $LASTEXITCODE)." }
            }
            Write-Host ""
            Write-Ok "Done. Please run build_windows.bat again (in a new window, so that the PATH is refreshed)."
            exit 0
        }
    } else {
        Write-Info "(winget is not available: please install the software above by hand.)"
    }
    Fail "Install the software listed above, then run build_windows.bat again."
}

# -----------------------------------------------------------------------------
# 3. Configure and build
# -----------------------------------------------------------------------------
$generatorArgs = @()
if ($vs) {
    $buildDir = Join-Path $Root 'build\windows-msvc'
    $major = ([version]$vs.installationVersion).Major
    switch ($major) {
        16 { $generatorArgs = @('-G', 'Visual Studio 16 2019', '-A', 'x64') }
        17 { $generatorArgs = @('-G', 'Visual Studio 17 2022', '-A', 'x64') }
        18 { $generatorArgs = @('-G', 'Visual Studio 18 2026', '-A', 'x64') }
        default { $generatorArgs = @('-A', 'x64') }   # let CMake pick the newest one
    }
} else {
    $buildDir = Join-Path $Root 'build\windows-mingw'
    if ($ninja) { $generatorArgs = @('-G', 'Ninja') } else { $generatorArgs = @('-G', 'MinGW Makefiles') }
    $generatorArgs += @("-DCMAKE_BUILD_TYPE=$Config")
}

if ($Clean -and (Test-Path $buildDir)) {
    Write-Step "Cleaning $buildDir"
    Remove-Item -Recurse -Force $buildDir
}

if ($SkipTests) { $generatorArgs += @('-DSNAKE_BUILD_TESTS=OFF') } else { $generatorArgs += @('-DSNAKE_BUILD_TESTS=ON') }

Write-Step "Configuring (the first time, GLFW, glm, miniaudio and GoogleTest are downloaded)"
& $cmake -S $Root -B $buildDir @generatorArgs
if ($LASTEXITCODE -ne 0) {
    Fail ("CMake could not configure the project. If the message above mentions a download," +
          " please check the internet connection (or the proxy) and try again.")
}

Write-Step "Building ($Config)"
& $cmake --build $buildDir --config $Config --parallel
if ($LASTEXITCODE -ne 0) { Fail "The build failed, see the messages above." }

$binDir = Join-Path $buildDir 'bin'
$exe = Join-Path $binDir 'snake.exe'
if (-not (Test-Path $exe)) { Fail "The build reported no error but $exe is missing." }

# -----------------------------------------------------------------------------
# 4. Test and package
# -----------------------------------------------------------------------------
$cmakeDir = Split-Path -Parent (Get-Command $cmake).Source
$ctest = Join-Path $cmakeDir 'ctest.exe'
$cpack = Join-Path $cmakeDir 'cpack.exe'
$reports = Join-Path $buildDir 'reports'

if (-not $SkipTests) {
    New-Item -ItemType Directory -Force -Path $reports | Out-Null
    # unit: every component; gl: a real OpenGL context (skipped if none);
    # integration: whole games with the auto-pilot.
    foreach ($label in @('unit', 'gl', 'integration')) {
        Write-Step "Running the $label tests"
        & $ctest --test-dir $buildDir -C $Config -L "^$label`$" --output-on-failure --no-tests=error `
            --output-junit (Join-Path $reports "junit-$label.xml") -j 8
        if ($LASTEXITCODE -ne 0) { Fail "Some $label tests failed, see above (report: $reports\junit-$label.xml)." }
    }
}

Write-Step "Packaging"
Push-Location $buildDir
& $cpack -C $Config -G ZIP | Out-Host
$packStatus = $LASTEXITCODE
Pop-Location
if ($packStatus -ne 0) { Fail "The packaging failed, see above." }

$dist = Join-Path $Root 'dist'
New-Item -ItemType Directory -Force -Path $dist | Out-Null
Copy-Item -Force $exe (Join-Path $dist 'snake.exe')
# Mesa's OpenGL, used only when the graphics driver has no OpenGL 3.3.
$mesa = Join-Path $binDir 'mesa'
if (Test-Path $mesa) { Copy-Item -Recurse -Force $mesa $dist }
Copy-Item -Force (Join-Path $Root 'README.md') (Join-Path $dist 'README.md')
Get-ChildItem (Join-Path $buildDir 'packages') -Filter '*.zip' | ForEach-Object {
    Copy-Item -Force $_.FullName $dist
    Write-Ok "Package: dist\$($_.Name)"
}

Write-Host ""
Write-Host "  Build complete:  $(Join-Path $dist 'snake.exe')" -ForegroundColor Green
Write-Host "  (a single file: it can be copied anywhere, no DLL needed)"
Write-Host ""

if ($NoRun) { exit 0 }
$launch = $Run
if (-not $launch) {
    $answer = Read-Host "  Launch Snake now? [Y/n]"
    $launch = -not ($answer -match '^[nN]')
}
if ($launch) { Start-Process -FilePath (Join-Path $dist 'snake.exe') -WorkingDirectory $dist }
exit 0
