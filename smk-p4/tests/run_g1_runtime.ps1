param([string]$BaselineRoot,[switch]$G2,[switch]$SharedFx,[switch]$G3)
$ErrorActionPreference = 'Stop'
$repo = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
Push-Location $repo
try {
    if ($G3 -and $SharedFx) { throw 'G3 requires the dry path' }
    if ($G3) { $G2 = $true }
    if ($SharedFx -and !$G2) { throw 'SharedFx requires G2' }
    $out = if ($G3) { 'build/g3/runtime' } elseif ($G2) { if ($SharedFx) { 'build/g2-fx' } else { 'build/g2' } } else { 'build/g1' }
    New-Item -ItemType Directory -Force $out | Out-Null
    $objects = @(Get-ChildItem build/harmony09/*.c.o | ForEach-Object FullName)
    if(!$objects) { throw 'Run run_harmony.ps1 first' }
    $runtime = 'smk-p4/components/amy_runtime'
    $flags = @('-std=c++17','-O2','-Wall','-Wextra','-Werror','-DSMKP4_SOUND_EDITOR=1','-DSMKP4_FULL_FACTORY_LIBRARY=1','-DSMKP4_HARMONY=1','-DSMKP4_UNIFIED_ENGINE=1','-DSMKP4_SOUND_LIBRARY=1','-DSMKP4_VOICES=8','-DAMY_NO_MINIAUDIO','-DAMY_SAMPLE_RATE=48000','-DAMY_BLOCK_SIZE=256','-DBLOCK_SIZE_BITS=8','-DAMY_PATCH_CHECKED_RESOURCE_ADMISSION=1','-DAMY_EXCLUSIVE_FM_PHASE_RESTART=1','-Isrc','-Ismk-p4/main','-Ismk-p4/components/audio_capture','-Ishared/smk_protocol','-Ismk-p4/tests/nvs_mocks')
    $gate = @('-DCONFIG_SMKP4_SAMPLE_ENGINE=1')
    if ($G2) { $gate += '-DCONFIG_SMKP4_SAMPLE_G2=1' }
    if ($SharedFx) { $gate += '-DCONFIG_SMKP4_SAMPLE_SHARED_FX=1' }
    $engineSources = @()
    if ($G3) {
        $gate += '-DCONFIG_SMKP4_GRANULAR_G3=1'
        $engineSources += 'smk-p4/components/audio_capture/granular_engine.cpp'
    }
    & g++ "-I$runtime" @flags $gate @engineSources smk-p4/tests/sample_g1_runtime_test.cpp "$runtime/amy_runtime.cpp" smk-p4/tests/heap_probe.cpp @objects '-Wl,--wrap=malloc' '-Wl,--wrap=calloc' '-Wl,--wrap=realloc' '-Wl,--wrap=free' -lm -o "$out/sample_g1_runtime_test.exe"
    if($LASTEXITCODE) { throw 'G1 Runtime compile failed' }
    & "$out/sample_g1_runtime_test.exe"
    if($LASTEXITCODE) { throw 'G1 Runtime verification failed' }
    if ($SharedFx) {
        & g++ "-I$runtime" @flags $gate smk-p4/tests/sample_g2_fx_test.cpp "$runtime/amy_runtime.cpp" @objects -lm -o "$out/sample_fx.exe"
        if ($LASTEXITCODE) { throw 'G2 FX compile failed' }
        New-Item -ItemType Directory -Force "$out/fixtures" | Out-Null
        & "$out/sample_fx.exe" "$out/fixtures"
        if ($LASTEXITCODE) { throw 'G2 FX verification failed' }
    }
    if ($BaselineRoot) {
        $base = Join-Path (Resolve-Path $BaselineRoot).Path $runtime
        foreach($case in @('baseline','enabled','disabled')) {
            $include = if ($case -eq 'baseline') { $base } else { $runtime }
            $compileFlags = @($flags)
            $sources = @()
            if ($case -eq 'enabled') { $compileFlags += $gate; $sources += $engineSources }
            & g++ "-I$include" @compileFlags @sources smk-p4/tests/arp_015_pcm_fixture.cpp "$include/amy_runtime.cpp" @objects -lm -o "$out/pcm-$case.exe"
            if($LASTEXITCODE) { throw "PCM fixture compile failed: $case" }
            & "$out/pcm-$case.exe" "$out/$case.pcm"
            if($LASTEXITCODE) { throw "PCM fixture failed: $case" }
        }
        $expected = (Get-FileHash "$out/baseline.pcm").Hash
        foreach ($case in @('enabled','disabled')) {
            if ((Get-FileHash "$out/$case.pcm").Hash -ne $expected) { throw "AMY PCM differs from G0.1: $case" }
        }
        Write-Output "PASS AMY PCM vs baseline with sampler enabled and disabled: $expected"
    }
} finally { Pop-Location }
