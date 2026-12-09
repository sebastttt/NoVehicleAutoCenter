$ErrorActionPreference = 'Stop'

$clang = Get-Command clang -ErrorAction SilentlyContinue | Select-Object -ExpandProperty Source -First 1
if (-not $clang -and (Test-Path 'C:\msys64\ucrt64\bin\clang.exe')) {
    $clang = 'C:\msys64\ucrt64\bin\clang.exe'
}
if (-not $clang) {
    throw 'clang not found in PATH or C:\msys64\ucrt64\bin\clang.exe'
}

$distDir = Join-Path $PSScriptRoot 'dist'
New-Item -ItemType Directory -Force -Path $distDir | Out-Null

$outFile = Join-Path $distDir 'NoVehicleAutoCenter.asi'
$srcFile = Join-Path $PSScriptRoot 'src\NoVehicleAutoCenter.c'

& $clang -shared -O2 -Wall -Wextra -Werror -o $outFile $srcFile -lpsapi -luser32
if ($LASTEXITCODE -ne 0) {
    exit $LASTEXITCODE
}

Write-Host "Built $outFile"
