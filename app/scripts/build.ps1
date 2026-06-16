param(
    [ValidateSet("Debug", "Release")]
    [string]$Configuration = "Release"
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$native = Join-Path $root "app"
$build = Join-Path $native "build"
& (Join-Path $native "scripts\generate-icon.ps1")
$cmake = Get-Command cmake -ErrorAction SilentlyContinue

if ($cmake) {
    cmake -S $native -B $build -A x64
    cmake --build $build --config $Configuration
    ctest --test-dir $build -C $Configuration --output-on-failure
    exit
}

$clang = Get-Command clang++ -ErrorAction SilentlyContinue
if (-not $clang -and (Test-Path "C:\App\LLVM\bin\clang++.exe")) { $clang = Get-Item "C:\App\LLVM\bin\clang++.exe" }
if (-not $clang) { throw "CMake + MSVC or clang++ is required." }

New-Item -ItemType Directory -Force $build | Out-Null
$common = @(
    "-std=c++20", "-O2",
    "-I", (Join-Path $native "include"),
    "-I", (Join-Path $root "vendor\librime\src"),
    (Join-Path $native "src\T9Core.cpp"),
    (Join-Path $native "src\Dictionary.cpp")
)
& $clang @common (Join-Path $native "tests\core_tests.cpp") "-o" (Join-Path $build "core_tests.exe")
if ($LASTEXITCODE -ne 0) { throw "Core test compilation failed." }
& (Join-Path $build "core_tests.exe")
if ($LASTEXITCODE -ne 0) { throw "Core tests failed." }
& $clang @common (Join-Path $native "tools\dictionary_builder.cpp") "-o" (Join-Path $build "dictionary_builder.exe")
if ($LASTEXITCODE -ne 0) { throw "Dictionary builder compilation failed." }

$llvmRc = Get-Command llvm-rc -ErrorAction SilentlyContinue
if (-not $llvmRc -and (Test-Path "C:\App\LLVM\bin\llvm-rc.exe")) { $llvmRc = Get-Item "C:\App\LLVM\bin\llvm-rc.exe" }
if (-not $llvmRc) { throw "llvm-rc or MSVC rc.exe is required." }
& $llvmRc "/fo" (Join-Path $build "T9Input.res") (Join-Path $native "resources\T9Input.rc")
if ($LASTEXITCODE -ne 0) { throw "Resource compilation failed." }

& $clang @common "-municode" `
    (Join-Path $native "src\RimeEngine.cpp") `
    (Join-Path $native "src\AdaptiveEngine.cpp") `
    (Join-Path $native "src\main.cpp") `
    (Join-Path $build "T9Input.res") `
    "-luser32" "-lshell32" "-lgdi32" "-ladvapi32" "-lole32" "-loleaut32" "-luiautomationcore" `
    "-o" (Join-Path $build "T9Input.exe")
if ($LASTEXITCODE -ne 0) { throw "Native application compilation failed." }
