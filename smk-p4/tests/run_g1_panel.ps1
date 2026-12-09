param([string]$LvglArchive = 'build/ui_blueprint_host/liblvgl_host.a',[switch]$G2,[switch]$G3,
      [string]$LvglRoot = 'smk-p4/managed_components/lvgl__lvgl')
$ErrorActionPreference = 'Stop'
$repo = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
Push-Location $repo
try {
    if (!(Test-Path $LvglArchive)) { throw 'Build the host archive with run_preview.ps1 -LvglOnly first' }
    New-Item -ItemType Directory -Force build/g1 | Out-Null
    $flags = @('-std=c++17','-O2','-Wall','-Wextra','-Werror','-DLV_CONF_INCLUDE_SIMPLE=1',
        "-I$LvglRoot",'-Ismk-p4/ui-preview','-Ismk-p4/components/audio_capture',
        '-Ismk-p4/components/amy_runtime','-Ismk-p4/main','-Isrc')
    if ($G2 -or $G3) { $flags += '-DCONFIG_SMKP4_SAMPLE_G2=1' }
    $sources = @('smk-p4/tests/sample_g1_panel_test.cpp', 'smk-p4/main/sample_panel.cpp')
    if ($G3) {
        $flags += '-DCONFIG_SMKP4_GRANULAR_G3=1','-DCONFIG_SMKP4_CAPTURE_GUITION_JC4880P443C_I_W=1'
        $sources = @('smk-p4/tests/grain_g4_panel_test.cpp', 'smk-p4/main/sample_panel.cpp',
                     'smk-p4/components/audio_capture/granular_engine.cpp')
    }
    & g++ @flags @sources $LvglArchive -o build/g1/sample_g1_panel_test.exe
    if ($LASTEXITCODE) { throw 'G1 SAMPLE panel compile failed' }
    & ./build/g1/sample_g1_panel_test.exe
    if ($LASTEXITCODE) { throw 'G1 SAMPLE panel test failed' }
} finally { Pop-Location }
