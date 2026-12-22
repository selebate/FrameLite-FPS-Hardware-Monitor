param(
    [string]$Source = 'native\main.cpp',
    [string]$Output = 'build\FrameLite.exe',
    [switch]$Console,
    [switch]$Bench,
    [switch]$PresentData,
    [string]$Toolchain = $env:FRAMELITE_TOOLCHAIN
)
$ErrorActionPreference = 'Stop'
$savedInclude = $env:INCLUDE
$savedLib = $env:LIB
Push-Location -LiteralPath (Split-Path -Parent $PSScriptRoot)
try {
    # A machine-local hint is optional, ignored by Git, and never packaged.
    if (!$Toolchain -and !(Get-Command cl.exe -CommandType Application -ErrorAction SilentlyContinue) -and
        (Test-Path -LiteralPath '.\build\toolchain.path' -PathType Leaf)) {
        $Toolchain = (Get-Content -LiteralPath '.\build\toolchain.path' -Encoding UTF8 -TotalCount 1).Trim()
    }
    if (!$Toolchain -and !(Get-Command cl.exe -CommandType Application -ErrorAction SilentlyContinue)) {
        throw 'C++ compiler not found. Open the x64 Native Tools Command Prompt for VS 2022 or later, then start PowerShell. See BUILDING.md.'
    }
    if (!$Toolchain -and $env:VSCMD_ARG_TGT_ARCH -and $env:VSCMD_ARG_TGT_ARCH -ne 'x64') {
        throw 'Use an x64 Visual Studio developer shell.'
    }
    $subsystem = if ($Console) { 'console' } else { 'windows' }
    $outDir = Split-Path -Parent $Output
    if ($outDir) { New-Item -Path $outDir -ItemType Directory -Force | Out-Null }
    if ($outDir -and ((Resolve-Path -LiteralPath $outDir).Path -ne (Get-Location).Path)) {
        $moduleDir = Join-Path $outDir 'vendor\PawnIO'
        New-Item -ItemType Directory -Path $moduleDir -Force | Out-Null
        $modules = @{
            AMDFamily17='DAE74615761B78BDF064DFB3E136252DDCC6FC727D88F14738D0E5800D427A91'
            SmbusPIIX4='91F9B4B1C39E3D399CE48477A89D8F6BD3E58A2241064A4DAEC3A1513DFF56E5'
            RyzenSMU='301D9CA397108E09F31BFBD5AC4C9BB4F352A5DE68532C32DB3BA7DDCDE93450'
        }
        foreach ($moduleName in $modules.Keys) {
            $sensorFile = ".\vendor\PawnIO\$moduleName.bin"
            if ((Get-FileHash -LiteralPath $sensorFile).Hash -ne $modules[$moduleName]) {
                throw "Unexpected module checksum for $moduleName"
            }
            $target=Join-Path $moduleDir "$moduleName.bin"
            if (!(Test-Path -LiteralPath $target) -or (Get-FileHash $target).Hash -ne $modules[$moduleName]) {
                Copy-Item -LiteralPath $sensorFile -Destination $moduleDir
            }
        }
    }
    $object = [IO.Path]::ChangeExtension($Output, '.obj')
    # Optimize the UI for size, keep the high-volume ETW consumer speed-optimized.
    # Separate the two compilers' cached objects (LLVM bitcode vs MSVC COFF).
    $flags = @('/nologo','/std:c++17','/EHsc','/MT','/Gy','/Gw','/utf-8','/W4','/DNOMINMAX','/DWIN32_LEAN_AND_MEAN',
        '/D_WIN32_WINNT=0x0A00','/DUNICODE','/D_UNICODE','/Inative',"/Fo$object",'/c')
    if ($Bench) { $flags += '/DFRAMELITE_TEST' }
    if ($Toolchain) {
        foreach ($required in 'llvm-bin\clang-cl.exe','llvm-bin\lld-link.exe','msvc-sdk\crt\include','msvc-sdk\sdk\include\um') {
            if (!(Test-Path -LiteralPath (Join-Path $Toolchain $required))) {
                throw "Invalid FRAMELITE_TOOLCHAIN directory. Missing $required"
            }
        }
        $cc = "$Toolchain\llvm-bin\clang-cl.exe"
        $linker = "$Toolchain\llvm-bin\lld-link.exe"
        $root = "$Toolchain\msvc-sdk"
        $env:INCLUDE = "$root\crt\include;$root\sdk\include\ucrt;$root\sdk\include\shared;$root\sdk\include\um;$root\sdk\include\winrt"
        $env:LIB = "$root\crt\lib\x86_64;$root\sdk\lib\ucrt\x86_64;$root\sdk\lib\um\x86_64"
        $flags += @('/clang:-Oz','/clang:-flto','-Wno-microsoft-include','-Wno-pragma-pack')
        $cacheTag = 'llvm-lto'
    } else {
        $cc = (Get-Command cl.exe -ErrorAction Stop).Source
        $flags += '/O1'
        $cacheTag = 'msvc'
        $linker = Join-Path (Split-Path -Parent $cc) 'link.exe'
        if (!(Test-Path -LiteralPath $linker -PathType Leaf)) { throw 'link.exe not found next to cl.exe.' }
    }
    $objects = @($object)
    if ($PresentData -or (Split-Path -Leaf $Source) -eq 'main.cpp') {
        New-Item -ItemType Directory -Path 'build' -Force | Out-Null
        $pm = 'vendor\PresentMon'
        $flags += @("/I$pm\PresentData",'/DPRESENTMON_ENABLE_DEBUG_TRACE=0')
        $common = Join-Path $pm 'IntelPresentMon\CommonUtilities'
        $files = @(Get-ChildItem "$pm\PresentData\*.cpp") + @(Get-Item "$common\Hash.cpp")
        $headers = Get-ChildItem $pm -Recurse -File | Where-Object Extension -in '.h','.hpp'
        $latest = ($headers + (Get-Item -LiteralPath $PSCommandPath) | Sort-Object LastWriteTimeUtc -Descending | Select-Object -First 1).LastWriteTimeUtc
        $pmFlags = @('/nologo','/std:c++20','/EHsc','/MT','/O2','/Gy','/Gw','/utf-8','/W2','/DNDEBUG','/DUNICODE','/D_UNICODE',
            '/D_WIN32_WINNT=0x0A00','/DWIN32_LEAN_AND_MEAN','/DPRESENTMON_ENABLE_DEBUG_TRACE=0','/c')
        if ($Toolchain) {
            $pmFlags += '/clang:-flto'
            # Only the vendored Intel code uses MSVC header casing and layout conventions.
            $pmFlags += @('-Wno-nonportable-include-path','-Wno-invalid-offsetof','-Wno-switch','-Wno-unused-value','-Wno-unused-but-set-variable')
        }
        foreach($file in $files) {
            $obj = "build\pm-$cacheTag-$($file.BaseName).obj"
            $objects += $obj
            $old = Get-Item -LiteralPath $obj -ErrorAction SilentlyContinue
            if (!$old -or $old.LastWriteTimeUtc -lt $latest -or $old.LastWriteTimeUtc -lt $file.LastWriteTimeUtc) {
                $options = $pmFlags
                if ($file.Name -eq 'Hash.cpp') {
                    $options = $pmFlags | Where-Object { $_ -notmatch '^/D(_WIN32_WINNT|WIN32_LEAN_AND_MEAN)' }
                }
                & $cc @options "/Fo$obj" $file.FullName
                if ($LASTEXITCODE) { throw "PresentData compilation failed for $($file.Name)" }
            }
        }
    }
    & $cc @flags $Source
    if ($LASTEXITCODE) { throw "Compile failed for $Source" }
    $libs = @('kernel32.lib','user32.lib','gdi32.lib','msimg32.lib','comdlg32.lib','comctl32.lib','dwmapi.lib','advapi32.lib','bcrypt.lib','shell32.lib','psapi.lib')
    $manifest = @()
    if (!$Console) {
        $manifest = @('/manifest:embed',"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'")
    }
    & $linker /nologo /machine:x64 "/subsystem:$subsystem" /opt:ref /opt:icf /dynamicbase /nxcompat "/out:$Output" @manifest @objects @libs tdh.lib ole32.lib
    if ($LASTEXITCODE) { throw "Link failed for $Output" }
} finally {
    $env:INCLUDE = $savedInclude
    $env:LIB = $savedLib
    Pop-Location
}
