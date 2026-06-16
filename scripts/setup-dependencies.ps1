param(
    [switch]$Force
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$vendor = Join-Path $root "vendor"
$librime = Join-Path $vendor "librime"
$wanxiang = Join-Path $vendor "rime-wanxiang"
$rimeIce = Join-Path $vendor "rime-ice"
$binary = Join-Path $vendor "librime-bin"
$archive = Join-Path $binary "librime.7z"
$extracted = Join-Path $binary "extracted"
$url = "https://github.com/rime/librime/releases/download/1.17.0/rime-33e7814-Windows-clang-x64.7z"
$librimeCommit = "d71168e9e8c8392ed219dca011dbc76b80727d6c"
$wanxiangCommit = "403c45c0e260e53fd8b73d7c08750efb626ab95d"
$rimeIceCommit = "82c0298031254299cf1265dad4ae7dd54013fdb7"

New-Item -ItemType Directory -Force $vendor, $binary | Out-Null

function Clone-Dependency([string]$Url, [string]$Path, [string]$Commit) {
    if ($Force -and (Test-Path $Path)) { Remove-Item -LiteralPath $Path -Recurse -Force }
    if (-not (Test-Path $Path)) {
        git init $Path
        git -C $Path remote add origin $Url
    }
    git -C $Path fetch --depth 1 origin $Commit
    git -C $Path checkout --detach $Commit
    if ($LASTEXITCODE -ne 0) { throw "Failed to prepare dependency at $Commit" }
}

Clone-Dependency "https://github.com/rime/librime.git" $librime $librimeCommit
Clone-Dependency "https://github.com/amzxyz/rime_wanxiang.git" $wanxiang $wanxiangCommit
Clone-Dependency "https://github.com/iDvel/rime-ice.git" $rimeIce $rimeIceCommit

if ($Force -or -not (Test-Path (Join-Path $extracted "dist\lib\rime.dll"))) {
    if ($Force -and (Test-Path $extracted)) { Remove-Item -LiteralPath $extracted -Recurse -Force }
    Invoke-WebRequest -Uri $url -OutFile $archive
    python -c "import py7zr" 2>$null
    if ($LASTEXITCODE -ne 0) { python -m pip install --user py7zr }
    @"
import pathlib, py7zr
archive = pathlib.Path(r'$archive')
target = pathlib.Path(r'$extracted')
target.mkdir(parents=True, exist_ok=True)
with py7zr.SevenZipFile(archive, 'r') as value:
    value.extractall(target)
"@ | python -
}

Write-Host "Dependencies are ready in $vendor"
