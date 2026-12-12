# Self-contained ETW integration test. The only elevated process is the optional,
# time-limited FrameLite benchmark, never the D3D11 reference applications.
param([switch]$Run,[switch]$RequestUac,[switch]$Single,[switch]$Components,[switch]$PawnCheck)
$ErrorActionPreference='Stop'
Push-Location -LiteralPath (Split-Path -Parent $PSScriptRoot)
$children=@()
try {
    if (!$Run) {
        & .\native\compile.ps1 -Bench -Output build\independent-test.exe
        $csc=Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
        & $csc /nologo /platform:x64 /codepage:65001 /optimize+ /r:System.Drawing.dll /r:System.Windows.Forms.dll /target:exe /out:build\FrameProbe.exe tests\Probe.cs tests\reference\Stats.cs tests\reference\RecentFrameWindow.cs tests\reference\RtssSource.cs
        if ($LASTEXITCODE) {throw 'Failed to build D3D11 probe'}
        return
    }
    $base=(Get-Location).Path
    $handles=@()
    $count=if($Single){1}else{2}
    for($i=0;$i -lt $count;$i++){
        $info=[Diagnostics.ProcessStartInfo]::new("$base\build\FrameProbe.exe",'--independent')
        $info.UseShellExecute=$false
        $info.RedirectStandardInput=$true
        $info.RedirectStandardOutput=$true
        $info.CreateNoWindow=$true
        $probe=[Diagnostics.Process]::Start($info)
        $children+=$probe
        $line=$probe.StandardOutput.ReadLineAsync()
        if (!$line.Wait(6500) -or [int64]$line.Result -le 0) {throw 'No test HWND'}
        $handles+=[int64]$line.Result
        Write-Output "D3D11 tester $i PID=$($probe.Id)"
    }
    $params="$($handles[0]) independent"
    if ($Components) {$params+=' components'}
    if ($PawnCheck) {$params+=' pawn-check'}
    if (!$Single){$params+=" switch=$($handles[1])"}
    $options=@{FilePath="$base\build\independent-test.exe";WorkingDirectory=$base;WindowStyle='Hidden';PassThru=$true;ArgumentList=$params}
    if ($RequestUac){$options.Verb='RunAs'}
    $started=[datetime]::UtcNow
    $bench=Start-Process @options
    foreach ($p in $children){$p.StandardInput.WriteLine('go'); $p.StandardInput.Close()}
    if (!$bench.WaitForExit(41000)){throw 'No response from benchmark'}
    $result=Get-Item -LiteralPath "$base\build\independent-result.txt"
    if ($result.LastWriteTimeUtc -lt $started){throw 'Missing current report'}
    $report=Get-Content $result.FullName -Raw
    Write-Output $report
    foreach($p in $children){
        if(!$p.WaitForExit(33000)){throw 'Probe timeout'}
        $log=$p.StandardOutput.ReadToEnd()
        Write-Output $log
        if ($p.ExitCode){throw "D3D11 test process $($p.Id) failed"}
    }
    if ($bench.ExitCode -ne 0 -or $report -notmatch 'ETW=1 traceError=0'){throw "ETW test failed ($($bench.ExitCode))"}
    if (!$Single -and !$report.Contains("pidSequence=$($children[0].Id),$($children[1].Id),$($children[0].Id)")){
        throw 'Unexpected PID sequence'
    }
    Write-Output 'Standalone test passed'
} finally {
    foreach($p in $children){if(!$p.HasExited){$p.StandardInput.Close()};$p.Dispose()}
    Pop-Location
}
