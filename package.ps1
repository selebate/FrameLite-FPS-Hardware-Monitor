# Local-only packaging. Never reads account configuration or pushes to GitHub.
[CmdletBinding()]
param([switch]$FetchGold)
$ErrorActionPreference='Stop'
Push-Location -LiteralPath $PSScriptRoot
try {
    & .\build.ps1 -StageOnly -Test -FetchGold:$FetchGold
    Add-Type -AssemblyName System.IO.Compression
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $out=Join-Path $PSScriptRoot 'dist'
    New-Item -ItemType Directory -Force -Path $out | Out-Null

    function Get-ReleaseEntries([string]$Dir,[string[]]$Extensions) {
        $base=Join-Path $PSScriptRoot $Dir
        foreach($entry in Get-ChildItem -LiteralPath $base -File -Recurse | Sort-Object -Property FullName){
            if($entry.Extension -in $Extensions){
                $entry.FullName.Substring($PSScriptRoot.Length+1).Replace('\','/')
            }
        }
    }
    function Write-FrameLiteArchive([string]$ZipName,[string]$Folder,[string[]]$Files,[bool]$Portable){
        $tmp=Join-Path $out ([IO.Path]::GetRandomFileName())
        try {
            $zip=[IO.Compression.ZipFile]::Open($tmp,[IO.Compression.ZipArchiveMode]::Create)
            try {
                foreach($rel in $Files | Sort-Object -Unique){
                    $src=Join-Path $PSScriptRoot $rel
                    $item=Get-Item -LiteralPath $src -Force
                    if($item.PSIsContainer -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)){
                        throw "Unexpected package entry: $rel"
                    }
                    $leaf=$rel
                    if($Portable -and $rel -eq 'build/FrameLite.exe'){$leaf='FrameLite.exe'}
                    if($Portable -and $rel -eq 'docs/QuickStart.txt'){$leaf='QuickStart.txt'}
                    [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip,$item.FullName,
                        "$Folder/$leaf",[IO.Compression.CompressionLevel]::Optimal)
                }
            }finally{$zip.Dispose()}
            $dest=Join-Path $out $ZipName
            Move-Item -LiteralPath $tmp -Destination $dest -Force
            Get-Item -LiteralPath $dest
        }finally{
            if(Test-Path -LiteralPath $tmp -PathType Leaf){Remove-Item -LiteralPath $tmp}
        }
    }

    $shared=@('THIRD_PARTY_NOTICES.md','vendor/PresentMon/LICENSE.txt','vendor/PresentMon/UPSTREAM.md',
        'vendor/PawnIO/README.md','vendor/PawnIO/COPYING','vendor/PawnIO/upstream-ci.yml.txt',
        'vendor/PawnIO/AMDFamily17.bin','vendor/PawnIO/RyzenSMU.bin','vendor/PawnIO/SmbusPIIX4.bin',
        'vendor/PawnIO/AMDFamily17.p','vendor/PawnIO/RyzenSMU.p','vendor/PawnIO/SmbusPIIX4.p',
        'vendor/PawnIO/sleepmode.inc','vendor/PawnIO/include/core.inc','vendor/PawnIO/include/extra.inc',
        'vendor/PawnIO/include/native.inc','vendor/PawnIO/include/ntstatus.inc','vendor/PawnIO/include/pawnio.inc',
        'vendor/PawnIO/include/util.inc')
    foreach($name in 'LICENSE','LICENSE.txt','LICENSE.md'){
        if(Test-Path -LiteralPath $name -PathType Leaf){$shared+=$name}
    }
    $docs=@('README.md','README.en.md','BUILDING.md','docs/USAGE.md','docs/USAGE.en.md','docs/QuickStart.txt')
    foreach($name in 'overview','first-open','low-window','metrics','frame-channels','frame-strip','appearance','overlay','fps','capture','compact','spacious','standard-access','single-row','single-detail',
                      'glass-home','glass-style','glass-hud','glass-strip','skins','midnight-home','terracotta-home','midnight-hud','terracotta-hud','single-order'){
        $docs+="docs/images/$name.png"
        $docs+="docs/images/en/$name.png"
    }
    $sources=$shared+$docs+@('.gitignore','.gitattributes','build.ps1','package.ps1','tests/ui.ps1',
        'tests/compare.ps1','tests/independent.ps1','tests/gold.ps1','native/compile.ps1')
    $sources+=@(Get-ReleaseEntries 'native' @('.cpp','.inl','.h'))
    $sources+=@(Get-ReleaseEntries 'vendor/PresentMon' @('.cpp','.h','.hpp'))
    $sources+=@(Get-ReleaseEntries 'tests' @('.cs','.cpp'))
    # The executable draws its own UI. Keep the illustrated guides in the
    # source archive and retain all module sources and notices at runtime.
    $portable=$shared+@('docs/QuickStart.txt','build/FrameLite.exe')
    if($portable -match '(?i)(^docs/(?!QuickStart\.txt$)|\.(png|bmp|gif|jpe?g|webp|svg|avif|tiff?)$)'){
        throw 'Keep illustrated guides and images out of the runtime ZIP.'
    }
    $archives=@(
        Write-FrameLiteArchive 'FrameLite-source.zip' 'FrameLite-source' $sources $false
        Write-FrameLiteArchive 'FrameLite-windows-x64.zip' 'FrameLite' $portable $true
    )
    $hashes=foreach($file in $archives){
        (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash.ToLowerInvariant()+'  '+$file.Name
    }
    Set-Content -LiteralPath (Join-Path $out 'SHA256SUMS.txt') -Value $hashes -Encoding ASCII
    $archives | Select-Object FullName,Length
    $hashes
}finally{Pop-Location}
