$ErrorActionPreference = 'Stop'
$repo = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
Push-Location $repo
try {
    New-Item -ItemType Directory -Force build/smk_p4_display | Out-Null
    foreach ($test in @('standalone_boot_test', 'display_geometry_test', 'display_dirty_test')) {
        & g++ -std=c++17 -O2 -Wall -Wextra -Werror "smk-p4/tests/$test.cpp" -o "build/smk_p4_display/$test.exe"
        if ($LASTEXITCODE -ne 0) { throw "Compilation failed: $test" }
        & "./build/smk_p4_display/$test.exe"
        if ($LASTEXITCODE -ne 0) { throw "Test failed: $test" }
        Write-Host "PASS: $test"
    }
    & g++ -std=c++17 -O2 -Wall -Wextra -Werror smk-p4/tests/pcm_test.cpp smk-p4/components/audio_pcm5102/pcm_test.cpp -o build/smk_p4_display/pcm_test.exe
    if ($LASTEXITCODE -ne 0) { throw 'PCM compilation failed' }
    & ./build/smk_p4_display/pcm_test.exe
    if ($LASTEXITCODE -ne 0) { throw 'PCM tests failed' }
    Write-Host 'PASS: PCM routing, conversion, bounds, fades, frequency, silence and restart'
    & g++ -std=c++17 -O2 -Wall -Wextra -Werror -Ismk-p4/tests/mocks smk-p4/tests/pcm_driver_test.cpp smk-p4/components/audio_pcm5102/pcm5102_output.cpp -o build/smk_p4_display/pcm_driver_test.exe
    if ($LASTEXITCODE -ne 0) { throw 'PCM driver compilation failed' }
    & ./build/smk_p4_display/pcm_driver_test.exe
    if ($LASTEXITCODE -ne 0) { throw 'PCM driver tests failed' }
    Write-Host 'PASS: I2S lifecycle, silent preload, PCM contract and injected failures (mock driver)'
    $capture = "smk-p4/components/audio_capture"
    & g++ -std=c++17 -O2 -Wall -Wextra -Werror "-I$capture" -Ismk-p4/tests/mocks smk-p4/tests/audio_capture_test.cpp "$capture/audio_capture.cpp" "$capture/capture_idf.cpp" -o build/smk_p4_display/audio_capture_test.exe
    if ($LASTEXITCODE) { throw "Capture compilation failed" }
    & ./build/smk_p4_display/audio_capture_test.exe
    if ($LASTEXITCODE) { throw "Capture tests failed" }
    Write-Host "PASS: audio capture lifecycle, PCM, metering and RX failure handling"
    & g++ -std=c++17 -O2 -Wall -Wextra -Werror "-I$capture" smk-p4/tests/recording_g01_test.cpp "$capture/audio_capture.cpp" "$capture/capture_command.cpp" "$capture/recording_session.cpp" "$capture/sample_store.cpp" "$capture/wave_export.cpp" -o build/smk_p4_display/recording_g01_test.exe
    if ($LASTEXITCODE) { throw 'G0.1 capture compilation failed' }
    $recordings = Join-Path ([IO.Path]::GetTempPath()) ("p4my-wave-" + [Guid]::NewGuid().ToString("N"))
    try {
        & ./build/smk_p4_display/recording_g01_test.exe $recordings
        if ($LASTEXITCODE) { throw 'G0.1 session and WAV tests failed' }
        & python smk-p4/tests/check_recording_g01_wave.py $recordings
        if ($LASTEXITCODE) { throw 'Independent WAV verification failed' }
    } finally {
        if (Test-Path -LiteralPath $recordings) {
            Get-ChildItem -LiteralPath $recordings -File | Remove-Item
            Remove-Item -LiteralPath $recordings
        }
    }
    & python -m unittest discover -s smk-p4/tests -p 'test_*.py'
    if ($LASTEXITCODE -ne 0) { throw 'P4 measurement parser tests failed' }
} finally { Pop-Location }
