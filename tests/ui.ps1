$ErrorActionPreference = 'Stop'
Push-Location -LiteralPath (Split-Path -Parent $PSScriptRoot)
try {
    & .\native\compile.ps1 -Console -Source tests\render_bench.cpp -Output build\render-bench.exe
    & .\build\render-bench.exe --check
    if ($LASTEXITCODE) { throw 'Panel rendering differs from an unclipped full paint' }
    & .\native\compile.ps1 -Bench -Output build\hover-bench.exe
    Copy-Item -LiteralPath .\build\hover-bench.exe -Destination .\build\refresh-bench.exe -Force
    $csc = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
    foreach ($test in 'Refresh', 'Hover', 'Resize') {
        $exe = ".\build\$($test.ToLowerInvariant())-ui.exe"
        & $csc /nologo /platform:x64 /codepage:65001 /optimize+ /warnaserror+ /target:exe "/out:$exe" /r:System.Drawing.dll "tests\$($test)UI.cs"
        if ($LASTEXITCODE) { throw "$test UI checks failed to compile" }
        & $exe
        if ($LASTEXITCODE) { throw "$test UI checks failed" }
    }
} finally {
    Pop-Location
}
