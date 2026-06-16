param(
    [switch]$SkipBuild
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$artifacts = Join-Path $root "artifacts"
$publish = Join-Path $root "publish"
$sourceStage = Join-Path $artifacts "corresponding-source"
$runtimeZip = Join-Path $artifacts "T9Input-Windows-x64.zip"
$sourceZip = Join-Path $artifacts "T9Input-corresponding-source.zip"

if (-not $SkipBuild) {
    & (Join-Path $root "app\scripts\publish.ps1")
    if ($LASTEXITCODE -ne 0) { throw "Publishing failed." }
}
if (-not (Test-Path (Join-Path $publish "T9Input.exe"))) {
    throw "Runtime publish directory is missing. Run without -SkipBuild first."
}

Remove-Item $artifacts -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force $artifacts, $sourceStage | Out-Null

Compress-Archive -Path (Join-Path $publish "*") -DestinationPath $runtimeZip -CompressionLevel Optimal

Copy-Item (Join-Path $root "LICENSE") $sourceStage -Force
Copy-Item (Join-Path $root "COPYRIGHT.md") $sourceStage -Force
Copy-Item (Join-Path $root "README.md") $sourceStage -Force
Copy-Item (Join-Path $root "THIRD_PARTY_NOTICES.md") $sourceStage -Force
Copy-Item (Join-Path $root "LICENSES") $sourceStage -Recurse -Force
Copy-Item (Join-Path $root "app") $sourceStage -Recurse -Force
Remove-Item (Join-Path $sourceStage "app\build") -Recurse -Force -ErrorAction SilentlyContinue

$wanxiangTarget = Join-Path $sourceStage "third-party-source\rime-wanxiang\dicts"
$iceTarget = Join-Path $sourceStage "third-party-source\rime-ice\cn_dicts"
New-Item -ItemType Directory -Force $wanxiangTarget, $iceTarget | Out-Null
Copy-Item (Join-Path $root "vendor\rime-wanxiang\dicts\zi.dict.yaml") $wanxiangTarget -Force
Copy-Item (Join-Path $root "vendor\rime-wanxiang\dicts\jichu.dict.yaml") $wanxiangTarget -Force
Copy-Item (Join-Path $root "vendor\rime-ice\cn_dicts\8105.dict.yaml") $iceTarget -Force
Copy-Item (Join-Path $root "vendor\rime-ice\cn_dicts\base.dict.yaml") $iceTarget -Force

Set-Content -Encoding utf8 (Join-Path $sourceStage "SOURCE_VERSIONS.txt") @"
librime source commit: d71168e9e8c8392ed219dca011dbc76b80727d6c
librime distributed binary: official 1.17.0 Windows clang x64 release
rime_wanxiang source commit: 403c45c0e260e53fd8b73d7c08750efb626ab95d
rime-ice source commit: 82c0298031254299cf1265dad4ae7dd54013fdb7
"@

Compress-Archive -Path (Join-Path $sourceStage "*") -DestinationPath $sourceZip -CompressionLevel Optimal
Remove-Item $sourceStage -Recurse -Force
Write-Host "Created $runtimeZip"
Write-Host "Created $sourceZip"
