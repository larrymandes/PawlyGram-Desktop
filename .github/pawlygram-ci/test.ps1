# PawlyGram Desktop. See LICENSE for licensing details.
param([string]$BuildDirectory = 'out')
$ErrorActionPreference = 'Stop'
Push-Location (Resolve-Path "$PSScriptRoot/../..")
try {
    cmake --build $BuildDirectory --config Release --target test_pawlygram --parallel 4
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    $suites = @(Get-Content "$BuildDirectory/pawlygram-tests/Release/suites.txt")
    if (!$suites.Count -or $suites.Count -ne @($suites | Sort-Object -Unique).Count) { throw 'Empty or duplicate suite manifest.' }
    foreach ($suite in $suites) {
        if ($suite -notmatch '^[a-z_]+$') { throw 'Invalid suite manifest entry.' }
        $exe = Resolve-Path "$BuildDirectory/pawlygram-tests/Release/test_pawlygram_$suite.exe"
        Write-Host "Running $suite"
        & $exe
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }
} finally {
    Pop-Location
}
