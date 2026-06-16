$ErrorActionPreference = "Stop"
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$native = Join-Path $root "app"
$publish = Join-Path $root "publish"

& (Join-Path $native "scripts\build.ps1") -Configuration Release
if ($LASTEXITCODE -ne 0) { throw "Native build failed." }

Remove-Item $publish -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force (Join-Path $publish "Data\Dictionaries") | Out-Null
New-Item -ItemType Directory -Force (Join-Path $publish "Data\Rime\shared\dicts") | Out-Null
New-Item -ItemType Directory -Force (Join-Path $publish "Data\Rime\user") | Out-Null
New-Item -ItemType Directory -Force (Join-Path $publish "Rime") | Out-Null
New-Item -ItemType Directory -Force (Join-Path $publish "Licenses") | Out-Null

Copy-Item (Join-Path $native "build\T9Input.exe") $publish -Force
Copy-Item (Join-Path $native "release\README.txt") $publish -Force
Copy-Item (Join-Path $root "vendor\librime-bin\extracted\dist\lib\rime.dll") (Join-Path $publish "Rime") -Force
Copy-Item (Join-Path $native "rime\*.yaml") (Join-Path $publish "Data\Rime\shared") -Force
Copy-Item (Join-Path $root "vendor\rime-wanxiang\dicts\zi.dict.yaml") (Join-Path $publish "Data\Rime\shared\dicts") -Force
Copy-Item (Join-Path $root "vendor\rime-wanxiang\dicts\jichu.dict.yaml") (Join-Path $publish "Data\Rime\shared\dicts") -Force
Remove-Item (Join-Path $publish "Data\Rime\user\build") -Recurse -Force -ErrorAction SilentlyContinue

# Keep a compact native dictionary as an offline fallback when librime cannot load.
& (Join-Path $native "build\dictionary_builder.exe") `
    (Join-Path $publish "Data\Dictionaries\T9Input-core.bin") `
    (Join-Path $root "vendor\rime-ice\cn_dicts\8105.dict.yaml") `
    (Join-Path $root "vendor\rime-ice\cn_dicts\base.dict.yaml") `
    --max-entries=160000
if ($LASTEXITCODE -ne 0) { throw "Fallback dictionary build failed." }
Remove-Item (Join-Path $publish "Data\Dictionaries\T9Input-extra.bin") -Force -ErrorAction SilentlyContinue

@'
{
  "pageSize": 6,
  "commitMethod": "SendInput",
  "theme": "Auto",
  "autoStart": false,
  "showGuide": false,
  "showHelp": false,
  "debugMode": false,
  "verticalOffset": 0,
  "horizontalOffset": 0,
  "toggleKeys": ["Divide", "NumLock"],
  "deleteKeys": ["Num7"],
  "separatorKeys": ["NumLock"]
}
'@ | Set-Content -Encoding utf8 (Join-Path $publish "Data\settings.json")
foreach ($name in @("user-dictionary.json", "selection-history.json", "association-history.json")) {
    Set-Content -Encoding utf8 (Join-Path $publish "Data\$name") "{}"
}
Remove-Item (Join-Path $publish "Data\Rime\user\*") -Recurse -Force -ErrorAction SilentlyContinue
Copy-Item (Join-Path $root "LICENSE") (Join-Path $publish "LICENSE.txt") -Force
Copy-Item (Join-Path $root "COPYRIGHT.md") $publish -Force
Copy-Item (Join-Path $root "THIRD_PARTY_NOTICES.md") $publish -Force
Copy-Item (Join-Path $root "LICENSES\*") (Join-Path $publish "Licenses") -Force
Set-Content -Encoding utf8 (Join-Path $publish "Data\dictionary-source.txt") @"
Primary engine: librime 1.17.0
Primary dictionary: rime_wanxiang (zi + jichu), commit 403c45c0e260e53fd8b73d7c08750efb626ab95d
Fallback dictionary: rime-ice (8105 + base), commit 82c0298031254299cf1265dad4ae7dd54013fdb7
User learning data: Data\Rime\user
Licenses and attribution: THIRD_PARTY_NOTICES.md and Licenses\
Matching source archive: T9Input-corresponding-source.zip in the GitHub release
"@
Write-Host "Published adaptive Rime/Wanxiang build to $publish"
