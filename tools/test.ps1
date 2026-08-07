# tools/test.ps1 — configure + build + run the host unit tests (CTest).
# Uses MinGW GCC from C:/msys64 and Ninja from the Pico SDK extension install.
# No Pico SDK or cross-compiler needed — tests run natively on the host.
#
# Usage:
#   powershell -File tools/test.ps1
param()
$ErrorActionPreference = 'Stop'

$NinjaExe  = "$env:USERPROFILE/.pico-sdk/ninja/v1.12.1/ninja.exe"
$GccExe    = "C:/msys64/mingw64/bin/gcc.exe"

# Prefer the documented MSYS2 toolchain, but allow a normal MinGW install
# already available on PATH for host-only tests.
if (-not (Test-Path $GccExe)) {
    $GccExe = (Get-Command gcc -ErrorAction Stop).Source
}

foreach ($p in @($NinjaExe, $GccExe)) {
    if (-not (Test-Path $p)) { throw "Missing required tool: $p" }
}

# Repo root is the parent of this tools/ dir.
$RepoRoot  = Split-Path -Parent $PSScriptRoot
$BuildDir  = "C:/buildfiles/wiliir-tests"

cmake -S "$RepoRoot/tests" -B $BuildDir -G Ninja `
    -DCMAKE_C_COMPILER="$GccExe" `
    -DCMAKE_MAKE_PROGRAM="$NinjaExe"
if ($LASTEXITCODE -ne 0) { throw "cmake configure failed ($LASTEXITCODE)" }

cmake --build $BuildDir
if ($LASTEXITCODE -ne 0) { throw "cmake build failed ($LASTEXITCODE)" }

ctest --test-dir $BuildDir --output-on-failure
if ($LASTEXITCODE -ne 0) { throw "ctest failed ($LASTEXITCODE)" }

Write-Host "All host tests passed."
