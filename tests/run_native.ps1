$ErrorActionPreference = 'Stop'
$kvFirmware = Split-Path $PSScriptRoot -Parent
Push-Location $kvFirmware
try {
    New-Item -ItemType Directory -Force -Path tests/build | Out-Null
    # WinLibs16 has a default-manifest linker path bug when installed under a
    # username containing spaces. This test-only specs override omits that
    # optional Windows manifest; it does not affect ESP-IDF or its firmware.
    @'
*endfile:
crtend.o%s

'@ | Set-Content -Encoding Ascii tests/build/no_manifest.specs
    $kvArgs = @('-specs=tests/build/no_manifest.specs','-std=c11','-Wall',
        '-Wextra','-Werror','-pedantic','-static','-Imain',
        'main/kv_audio_pcm.c','main/kv_wav.c','tests/audio_pcm_test.c','-o','tests/build/audio_pcm_test.exe')
    & gcc @kvArgs
    if ($LASTEXITCODE -ne 0) { throw 'Native compilation failed' }
    & .\tests\build\audio_pcm_test.exe main/assets/voice_sample.wav
    if ($LASTEXITCODE -ne 0) { throw 'Native validation failed' }
    $kvVoiceArgs = @('-specs=tests/build/no_manifest.specs','-std=c11','-Wall',
        '-Wextra','-Werror','-pedantic','-static','-Imain',
        'main/kv_audio_pcm.c','main/kv_wav.c','main/kv_voice_state.c','main/kv_record_buffer.c',
        'tests/voice_recording_test.c','-o','tests/build/voice_recording_test.exe')
    & gcc @kvVoiceArgs
    if ($LASTEXITCODE -ne 0) { throw 'Voice native compilation failed' }
    & .\tests\build\voice_recording_test.exe
    if ($LASTEXITCODE -ne 0) { throw 'Voice native validation failed' }
    $kvProcessArgs = @('-specs=tests/build/no_manifest.specs','-std=c11','-Wall',
        '-Wextra','-Werror','-pedantic','-static','-Imain',
        'main/kv_audio_pcm.c','main/kv_wav.c','main/kv_voice_process.c','tests/voice_process_test.c',
        '-o','tests/build/voice_process_test.exe')
    & gcc @kvProcessArgs
    if ($LASTEXITCODE -ne 0) { throw 'Voice processing native compilation failed' }
    & .\tests\build\voice_process_test.exe main/assets/voice_sample.wav
    if ($LASTEXITCODE -ne 0) { throw 'Voice processing native validation failed' }
    $kvLfs = 'managed_components/joltwallet__littlefs/src/littlefs'
    $kvStorageArgs = @('-specs=tests/build/no_manifest.specs','-std=c11','-Wall',
        '-Wextra','-Werror','-pedantic','-static','-Imain',"-I$kvLfs",
        '-DLFS_NO_MALLOC','-DLFS_NO_DEBUG','-DLFS_NO_WARN','-DLFS_NO_ERROR',
        'main/kv_audio_pcm.c','main/kv_wav.c','main/kv_message_manager.c',
        'main/kv_storage_commands.c',"$kvLfs/lfs.c","$kvLfs/lfs_util.c",
        'tests/storage_test.c','-o','tests/build/storage_test.exe')
    & gcc @kvStorageArgs
    if ($LASTEXITCODE -ne 0) { throw 'Storage native compilation failed' }
    & .\tests\build\storage_test.exe
    if ($LASTEXITCODE -ne 0) { throw 'Storage native validation failed' }
    $kvPosixArgs = @('-specs=tests/build/no_manifest.specs','-std=c11','-Wall',
        '-Wextra','-Werror','-pedantic','-static','-Imain',
        'main/kv_wav.c','main/kv_message_manager.c','main/kv_fs_posix.c',
        'tests/storage_posix_test.c','-o','tests/build/storage_posix_test.exe')
    & gcc @kvPosixArgs
    if ($LASTEXITCODE -ne 0) { throw 'POSIX storage compilation failed' }
    $kvPosixRoot = Join-Path 'tests/build' ('posix-' + [guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Path $kvPosixRoot | Out-Null
    & .\tests\build\storage_posix_test.exe $kvPosixRoot
    if ($LASTEXITCODE -ne 0) { throw 'POSIX storage validation failed' }
    $kvJson='managed_components/espressif__cjson/cJSON'
    $kvNetworkArgs=@('-specs=tests/build/no_manifest.specs','-std=c11','-Wall',
        '-Wextra','-Werror','-pedantic','-static','-Imain',"-I$kvJson",'-DCJSON_HIDE_SYMBOLS',
        'main/kv_net_policy.c','main/kv_net_protocol.c',"$kvJson/cJSON.c",
        'tests/network_test.c','-o','tests/build/network_test.exe')
    & gcc @kvNetworkArgs
    if ($LASTEXITCODE -ne 0) { throw 'Network native compilation failed' }
    & .\tests\build\network_test.exe
    if ($LASTEXITCODE -ne 0) { throw 'Network native validation failed' }
    $kvHttpArgs=@('-specs=tests/build/no_manifest.specs','-std=c11','-Wall',
        '-Wextra','-Werror','-pedantic','-static','-Itests/http_host','-Imain',"-I$kvJson",'-DCJSON_HIDE_SYMBOLS',
        'main/kv_net_policy.c','main/kv_net_protocol.c','main/kv_http_client.c',"$kvJson/cJSON.c",
        'tests/http_client_test.c','-o','tests/build/http_client_test.exe')
    & gcc @kvHttpArgs
    if ($LASTEXITCODE -ne 0) { throw 'HTTP adapter native compilation failed' }
    & .\tests\build\http_client_test.exe
    if ($LASTEXITCODE -ne 0) { throw 'HTTP adapter native validation failed' }
    $kvNvsArgs=@('-specs=tests/build/no_manifest.specs','-std=c11','-Wall',
        '-Wextra','-Werror','-pedantic','-static','-Itests/http_host','-Imain',
        'main/kv_net_policy.c','main/kv_device_config.c','tests/device_config_test.c',
        '-o','tests/build/device_config_test.exe')
    & gcc @kvNvsArgs
    if ($LASTEXITCODE -ne 0) { throw 'NVS adapter native compilation failed' }
    & .\tests\build\device_config_test.exe
    if ($LASTEXITCODE -ne 0) { throw 'NVS adapter native validation failed' }
} finally {
    Pop-Location
}
