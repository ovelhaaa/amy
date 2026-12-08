param([string]$BaselineRoot)
$ErrorActionPreference = 'Stop'
$repo = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
Push-Location $repo
try {
    $out = 'build/g1'
    New-Item -ItemType Directory -Force $out | Out-Null
    $objects = @(Get-ChildItem build/harmony09/*.c.o | ForEach-Object FullName)
    if(!$objects) { throw 'Run run_harmony.ps1 first' }
    $runtime = 'smk-p4/components/amy_runtime'
    $flags = @('-std=c++17','-O2','-Wall','-Wextra','-Werror','-DSMKP4_SOUND_EDITOR=1','-DSMKP4_FULL_FACTORY_LIBRARY=1','-DSMKP4_HARMONY=1','-DSMKP4_UNIFIED_ENGINE=1','-DSMKP4_SOUND_LIBRARY=1','-DSMKP4_VOICES=8','-DAMY_NO_MINIAUDIO','-DAMY_SAMPLE_RATE=48000','-DAMY_BLOCK_SIZE=256','-DBLOCK_SIZE_BITS=8','-DAMY_PATCH_CHECKED_RESOURCE_ADMISSION=1','-DAMY_EXCLUSIVE_FM_PHASE_RESTART=1','-Isrc','-Ismk-p4/main','-Ismk-p4/components/audio_capture','-Ishared/smk_protocol','-Ismk-p4/tests/nvs_mocks')
    $gate = '-DCONFIG_SMKP4_SAMPLE_ENGINE=1'
    & g++ "-I$runtime" @flags $gate smk-p4/tests/sample_g1_runtime_test.cpp "$runtime/amy_runtime.cpp" smk-p4/tests/heap_probe.cpp @objects '-Wl,--wrap=malloc' '-Wl,--wrap=calloc' '-Wl,--wrap=realloc' '-Wl,--wrap=free' -lm -o "$out/sample_g1_runtime_test.exe"
    if($LASTEXITCODE) { throw 'G1 Runtime compile failed' }
    & "$out/sample_g1_runtime_test.exe"
    if($LASTEXITCODE) { throw 'G1 Runtime verification failed' }
    if ($BaselineRoot) {
        $base = Join-Path (Resolve-Path $BaselineRoot).Path $runtime
        foreach($case in @('baseline','enabled','disabled')) {
            $include = if ($case -eq 'baseline') { $base } else { $runtime }
            $compileFlags = @($flags)
            if ($case -eq 'enabled') { $compileFlags += $gate }
            & g++ "-I$include" @compileFlags smk-p4/tests/arp_015_pcm_fixture.cpp "$include/amy_runtime.cpp" @objects -lm -o "$out/pcm-$case.exe"
            if($LASTEXITCODE) { throw "PCM fixture compile failed: $case" }
            & "$out/pcm-$case.exe" "$out/$case.pcm"
            if($LASTEXITCODE) { throw "PCM fixture failed: $case" }
        }
        $expected = (Get-FileHash "$out/baseline.pcm").Hash
        foreach ($case in @('enabled','disabled')) {
            if ((Get-FileHash "$out/$case.pcm").Hash -ne $expected) { throw "AMY PCM differs from G0.1: $case" }
        }
        Write-Output "PASS AMY PCM vs G0.1 with G1 enabled and disabled: $expected"
    }
} finally { Pop-Location }
