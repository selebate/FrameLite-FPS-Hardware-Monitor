param([switch]$Test, [switch]$Live, [switch]$Sensors, [switch]$StageOnly, [switch]$FetchGold)
$ErrorActionPreference = 'Stop'
Push-Location -LiteralPath $PSScriptRoot
try {
    & .\native\compile.ps1
    if ($Test -or $Live -or $FetchGold) {
        $goldReady = & .\tests\gold.ps1 -Fetch:$FetchGold
        if (!$goldReady) {
            Write-Warning 'No cached upstream traces; skipping only trace_replay. Use -Test -FetchGold to download and verify the optional test data.'
        }
        foreach ($suite in 'stats','access','report','mahm','hwinfo','sensor_sources','editor','page_layout','compact_hud','hud_style','refresh','sensor_worker','energy','zen_temperature','zen_clocks','spd_temperature','gpu_extra','nvidia_live','present_frames','game_target','capture','frame_channels','trace_replay') {
            if ($suite -eq 'trace_replay' -and !$goldReady) { continue }
            $exe = "build\$($suite)_tests.exe"
            $useCore = $suite -in 'capture','trace_replay'
            & .\native\compile.ps1 -Source "native\$($suite)_tests.cpp" -Output $exe -Console -PresentData:$useCore
            & ".\$exe"
            if ($LASTEXITCODE) { throw "Native $suite tests failed" }
            if ($suite -eq 'trace_replay') {
                & ".\$exe" --all-display
                if ($LASTEXITCODE) { throw 'Extended ETW replay failed' }
            }
        }
        if ($Live) {
            & .\native\compile.ps1 -Bench -Output build\native-bench.exe
            & .\tests\compare.ps1
            & .\tests\compare.ps1 -Run -Sensors:$Sensors
        }
    }
    if($StageOnly){Get-Item -LiteralPath .\build\FrameLite.exe | Select-Object FullName,Length,LastWriteTime;return}
    Copy-Item -LiteralPath .\build\FrameLite.exe -Destination .\FrameLite.exe -Force
    Get-Item -LiteralPath .\FrameLite.exe | Select-Object FullName,Length,LastWriteTime
} finally {
    Pop-Location
}
