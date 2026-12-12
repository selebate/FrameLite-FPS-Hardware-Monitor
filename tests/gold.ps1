# Local test inputs only. Network access is explicitly opt-in.
param([switch]$Fetch)
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$dir=Join-Path $root 'build\upstream\Tests\Gold'
$archive=Join-Path $PSScriptRoot 'presentmon-gold-2.3.1.zip'
$base='https://raw.githubusercontent.com/GameTechDev/PresentMon/717c5bf14e80a4a06b70cd16415ae8d40a7ce201/Tests/Gold'
$expected=[ordered]@{
    'test_case_0.etl'='7127ED1325FD9D179604DF2A7356DC3C4CB805CB15220175E34B4FAF918A31BE'
    'test_case_0_v1.csv'='CC8A702E1113E65F1A6B18AAA9F3A41EE7EAA4508EFB89F5F17ABD7ADC7AC119'
    'test_case_2.etl'='71194538CF20CCE3ADA1FEBCE98DD12E978920DB00ADEE7FDD1AF2886983FAF3'
    'test_case_2_v1.csv'='32DB8E379D250B8792AED97B29C5C44A922ACD6E552AFD5B57E65F9DA27CF6BE'
}
if(Test-Path -LiteralPath $archive -PathType Leaf) {
    if((Get-FileHash -LiteralPath $archive).Hash -ne 'A75BF44C210AEB03F578CF0944E0B38EAC9ADE6CF701C802D2804C7DDC923830'){
        throw 'Unexpected local PresentMon fixture checksum'
    }
    Expand-Archive -LiteralPath $archive -DestinationPath $dir -Force
}
foreach($name in $expected.Keys){
    $target=Join-Path $dir $name
    if(!(Test-Path -LiteralPath $target -PathType Leaf)){
        if(!$Fetch){return $false}
        New-Item -ItemType Directory -Path $dir -Force | Out-Null
        $download=Join-Path $dir ([IO.Path]::GetRandomFileName())
        try{
            Invoke-WebRequest -UseBasicParsing -Uri "$base/$name" -OutFile $download -TimeoutSec 90
            if((Get-FileHash -LiteralPath $download).Hash -ne $expected[$name]){throw "Upstream file mismatch: $name"}
            Move-Item -LiteralPath $download -Destination $target
        }finally{
            if(Test-Path -LiteralPath $download -PathType Leaf){Remove-Item -LiteralPath $download}
        }
    }
    if((Get-FileHash -LiteralPath $target).Hash -ne $expected[$name]){throw "Test file mismatch: $name"}
}
return $true
