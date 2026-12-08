param([switch]$Sanitize)
$ErrorActionPreference = 'Stop'
$repo = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
Push-Location $repo
try {
    $out = 'build/g2'
    New-Item -ItemType Directory -Force "$out/fixtures" | Out-Null
    $extra = if ($Sanitize) { @('-fsanitize=undefined','-fsanitize-undefined-trap-on-error') } else { @() }
    & g++ -std=c++17 -O2 -Wall -Wextra -Werror @extra -DCONFIG_SMKP4_SAMPLE_G2=1 -Ismk-p4/components/audio_capture -Ismk-p4/components/amy_runtime smk-p4/tests/sample_g2_test.cpp -o "$out/sample_g2_test.exe"
    if ($LASTEXITCODE) { throw 'G2 DSP compile failed' }
    & "$out/sample_g2_test.exe" "$out/fixtures"
    if ($LASTEXITCODE) { throw 'G2 DSP verification failed' }
} finally { Pop-Location }
