param([switch]$Run, [switch]$Sensors)
$ErrorActionPreference = 'Stop'
Push-Location -LiteralPath (Split-Path -Parent $PSScriptRoot)
try {
    if (!$Run) {
        New-Item -ItemType Directory -Path 'build' -Force | Out-Null
        $csc = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
        $flags = @('/nologo', '/platform:x64', '/codepage:65001', '/optimize+', '/warnaserror+',
            '/r:System.Windows.Forms.dll', '/r:System.Drawing.dll')
        & $csc @flags '/target:winexe' '/main:FrameLite.LegacyBench' '/out:build\legacy-bench.exe' 'tests\reference\*.cs' 'tests\Compare.cs'
        if ($LASTEXITCODE) { throw 'Failed to compile legacy benchmark' }
        & $csc @flags '/target:exe' '/out:build\Probe.exe' 'tests\Probe.cs' 'tests\reference\Stats.cs' 'tests\reference\RecentFrameWindow.cs' 'tests\reference\RtssSource.cs'
        if ($LASTEXITCODE) { throw 'Failed to compile D3D11 probe' }
        & $csc @flags '/target:exe' '/define:RUNNER' '/out:build\compare.exe' 'tests\Compare.cs'
        if ($LASTEXITCODE) { throw 'Failed to compile benchmark runner' }
        Write-Output 'Compiled the legacy benchmark, probe and runner. Build native-bench.exe separately before using -Run.'
    } else {
        foreach ($program in 'Probe', 'legacy-bench', 'native-bench', 'compare') {
            if (!(Test-Path -LiteralPath "build\$program.exe" -PathType Leaf)) { throw "Missing build\$program.exe" }
        }
        if ($Sensors) { & '.\build\compare.exe' sensors } else { & '.\build\compare.exe' }
        if ($LASTEXITCODE) { throw 'Comparison failed. Check probe output and both result files.' }
    }
} finally {
    Pop-Location
}
