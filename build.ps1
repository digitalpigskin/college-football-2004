# College Football 2004 recomp (NCAA Football 2004, original Xbox, USA) - native Windows build.
# The PowerShell counterpart of build.sh.
#
# Finds the disc image in assets\, extracts default.xbe when needed, writes config\game.toml with
# the host-tools xbe_symbols on first run, then configures and builds the game with clang against
# the MSVC runtime, inside the Visual Studio developer environment.
#
#   .\build.ps1                 release preset
#   .\build.ps1 -Preset debug   any Windows configure preset from CMakePresets.json
#
# Needs: LLVM (clang), CMake, Ninja, Python 3, the Vulkan SDK (VULKAN_SDK set) and the Visual Studio
# 2022 Build Tools with the C++ workload. ncaa2004-windows-agent\setup-windows.ps1 installs them all.
param([string]$Preset = "release")
$ErrorActionPreference = "Stop"
$Root = $PSScriptRoot
Set-Location $Root

$GameXbe = "default.xbe"
$GameExe = "NCAA2004.exe"
$Out = Join-Path $Root "out\build\$Preset"
$HostOut = Join-Path $Root "out\build\windows-host-tools"

function Say([string]$text) { Write-Host $text }
function Die([string]$text) { Write-Host "error: $text" -ForegroundColor Red; exit 1 }
# a native command failing stops the script, as set -e does in build.sh
# Native tools (cmake, ninja) print warnings on stderr. Once the output is redirected
# (.\build.ps1 *> build.log), Windows PowerShell turns each stderr line into an error record, and
# "Stop" would end the build at the first warning. The exit code alone decides.
function Run([scriptblock]$cmd) {
    $ErrorActionPreference = "Continue"
    & $cmd; if ($LASTEXITCODE -ne 0) { Die "command failed ($LASTEXITCODE): $cmd" }
}

Say ""
Say "  NCAA Football 2004 - build ($Preset)"
Say "  ================================================"
Say ""

# ---- tools ----------------------------------------------------------------
Say "[1/4] Toolchain"
$missing = @("clang", "clang++", "cmake", "ninja") | Where-Object { -not (Get-Command $_ -ErrorAction SilentlyContinue) }
if ($missing) { Die "missing: $($missing -join ', '). Install LLVM, CMake and Ninja, then run this again." }
(& clang++ --version)[0]

# clang links against the MSVC runtime and the Windows SDK: take the developer environment's
# variables (INCLUDE, LIB, PATH ...) into this session unless it already has them.
if (-not $env:VCToolsInstallDir) {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
    if (-not (Test-Path $vswhere)) { Die "Visual Studio (Build Tools) is not installed: vswhere.exe is missing." }
    $vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $vs) { Die "no Visual Studio with the C++ x64 tools was found (install the 'Desktop development with C++' workload)." }
    $vcvars = Join-Path $vs "VC\Auxiliary\Build\vcvars64.bat"
    # vcvars itself calls vswhere by name
    $env:PATH = "$(Split-Path $vswhere);$env:PATH"
    foreach ($line in (& cmd.exe /d /c "`"$vcvars`" >nul && set")) {
        if ($line -match '^([^=]+)=(.*)$') { Set-Item -Path "env:$($Matches[1])" -Value $Matches[2] }
    }
    if (-not $env:VCToolsInstallDir) { Die "vcvars64.bat did not set up the MSVC environment." }
}
Say "      MSVC $env:VCToolsVersion, Windows SDK $env:WindowsSDKVersion"
if (-not $env:VULKAN_SDK -or -not (Test-Path (Join-Path $env:VULKAN_SDK "Include\vulkan\vulkan.h"))) {
    Die "the Vulkan SDK is missing (VULKAN_SDK not set or incomplete). Install it from LunarG, then open a new terminal."
}
Say "      Vulkan SDK $env:VULKAN_SDK"

if (-not (Test-Path (Join-Path $Root "sdk\cmake\XbeRecomp.cmake"))) { Die "the SDK is missing at sdk\. Run: git submodule update --init" }
if (-not (Test-Path (Join-Path $Root "sdk\xdk\5455\layout.toml"))) { Die "sdk\xdk\5455\layout.toml is missing; see docs\xdk-5455.md." }

# ---- game image -----------------------------------------------------------
Say "[2/4] Game files"
$xbe = Join-Path $Root "assets\$GameXbe"
if (-not (Test-Path $xbe)) {
    $iso = Get-ChildItem (Join-Path $Root "assets") -Filter *.iso -File -ErrorAction SilentlyContinue | Select-Object -First 1
    if (-not $iso) {
        Say "  Put the game in assets\ first:"
        Say "    $Root\assets"
        Say "  Either a disc image (.iso), or $GameXbe with the extracted game files beside it."
        exit 1
    }
    $python = if (Get-Command python -ErrorAction SilentlyContinue) { "python" } elseif (Get-Command py -ErrorAction SilentlyContinue) { "py" } else { $null }
    if (-not $python) { Die "Python 3 is required to extract $GameXbe from $($iso.Name)" }
    Say "  extracting $GameXbe from $($iso.Name)"
    Run { & $python (Join-Path $Root "tools\xiso_extract.py") extract $iso.FullName (Join-Path $Root "assets") --only $GameXbe }
}
if (-not (Test-Path $xbe)) { Die "assets\$GameXbe is still missing after extraction." }

# ---- config ---------------------------------------------------------------
Say "[3/4] XDK symbols"
$config = Join-Path $Root "config\game.toml"
if (Test-Path $config) {
    Say "      config\game.toml already present; not overwriting it"
} else {
    if (-not (Test-Path (Join-Path $Root "sdk\xdk\5455\signatures.toml"))) { Die "sdk\xdk\5455\signatures.toml is missing; see docs\xdk-5455.md." }
    Say "      building host tools"
    Run { cmake --preset windows-host-tools | Out-Null }
    Run { cmake --build --preset windows-host-tools --target xbe_symbols | Out-Null }
    $tmp = Join-Path $Root "config\.game.toml.$PID"
    try {
        Say "      generating config\game.toml"
        & { $ErrorActionPreference = "Continue"; & (Join-Path $HostOut "xbe_symbols.exe") "assets\$GameXbe" sdk\xdk --out $tmp }
        if ($LASTEXITCODE -ne 0) { Die "xbe_symbols could not write config\game.toml (is the 5455 signature set usable?)" }
        if (-not (Test-Path $tmp) -or (Get-Item $tmp).Length -eq 0) { Die "xbe_symbols wrote an empty config\game.toml" }
        Move-Item $tmp $config
    } finally {
        Remove-Item $tmp -ErrorAction SilentlyContinue
    }
}

# ---- game ----------------------------------------------------------------
Say "[4/4] Game code"
Run { cmake --preset $Preset }
Say "      first build recompiles the image; expect a long build"
Run { cmake --build --preset $Preset }

Say ""
Say "  Built."
Say "  $Out\$GameExe"
Say ""
