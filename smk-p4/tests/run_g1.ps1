param([switch]$Sanitize)
$ErrorActionPreference='Stop'
$repo = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
Push-Location $repo
try {
    $out='build/g1'
    New-Item -Force -ItemType Directory $out | Out-Null
    & python smk-p4/tests/generate_g1_fixtures.py "$out/fixtures"
    if($LASTEXITCODE) { throw 'G1 fixture generation failed' }
    $extra = if ($Sanitize) { @('-fsanitize=undefined','-fsanitize-undefined-trap-on-error') } else { @() }
    & g++ -std=c++17 -O2 -Wall -Wextra -Werror -pthread @extra -Ismk-p4/components/audio_capture -Ismk-p4/components/amy_runtime smk-p4/tests/sample_g1_test.cpp -o "$out/sample_g1_test.exe"
    if($LASTEXITCODE) { throw 'G1 host compile failed' }
    & "$out/sample_g1_test.exe" "$out/fixtures"
    if($LASTEXITCODE) { throw 'G1 host test failed' }
} finally { Pop-Location }
