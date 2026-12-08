param([string]$LvglArchive = 'build/ui_blueprint_host/liblvgl_host.a',[switch]$G2)
$ErrorActionPreference = 'Stop'
$repo = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
Push-Location $repo
try {
    if (!(Test-Path $LvglArchive)) { throw 'Build the host archive with run_preview.ps1 -LvglOnly first' }
    New-Item -ItemType Directory -Force build/g1 | Out-Null
    $flags = @('-std=c++17','-O2','-Wall','-Wextra','-Werror','-DLV_CONF_INCLUDE_SIMPLE=1',
        '-Ismk-p4/managed_components/lvgl__lvgl','-Ismk-p4/ui-preview','-Ismk-p4/components/audio_capture',
        '-Ismk-p4/components/amy_runtime','-Ismk-p4/main')
    if ($G2) { $flags += '-DCONFIG_SMKP4_SAMPLE_G2=1' }
    & g++ @flags smk-p4/tests/sample_g1_panel_test.cpp smk-p4/main/sample_panel.cpp $LvglArchive -o build/g1/sample_g1_panel_test.exe
    if ($LASTEXITCODE) { throw 'G1 SAMPLE panel compile failed' }
    & ./build/g1/sample_g1_panel_test.exe
    if ($LASTEXITCODE) { throw 'G1 SAMPLE panel test failed' }
} finally { Pop-Location }
