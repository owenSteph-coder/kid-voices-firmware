$ErrorActionPreference='Stop'
Push-Location (Split-Path $PSScriptRoot -Parent)
try {
    New-Item -ItemType Directory -Path tests/build -Force | Out-Null
    @'
*endfile:
crtend.o%s

'@ | Set-Content -LiteralPath tests/build/no_manifest.specs -Encoding ASCII
    $kvLfs='managed_components/joltwallet__littlefs/src/littlefs'
    $kvArgs=@('-specs=tests/build/no_manifest.specs','-std=c11','-Wall','-Wextra','-Werror','-pedantic','-static','-Imain',"-I$kvLfs",
        '-DLFS_NO_MALLOC','-DLFS_NO_DEBUG','-DLFS_NO_WARN','-DLFS_NO_ERROR',
        'main/kv_audio_pcm.c','main/kv_wav.c','main/kv_message_manager.c','main/kv_storage_commands.c','main/kv_msg_journal.c',
        "$kvLfs/lfs.c","$kvLfs/lfs_util.c",'tests/message_transfer_test.c','-o','tests/build/message_transfer_test.exe')
    & gcc @kvArgs
    if ($LASTEXITCODE -ne 0) { throw 'Voice transfer native compilation failed' }
    & .\tests\build\message_transfer_test.exe
    if ($LASTEXITCODE -ne 0) { throw 'Voice transfer native tests failed' }
    $kvJson='managed_components/espressif__cjson/cJSON'
    $kvWireArgs=@('-specs=tests/build/no_manifest.specs','-std=c11','-Wall','-Wextra','-Werror','-pedantic','-static','-Imain',"-I$kvJson",'-DCJSON_HIDE_SYMBOLS',
        'main/kv_wav.c','main/kv_msg_journal.c','main/kv_msg_protocol.c','main/kv_net_protocol.c',"$kvJson/cJSON.c",'tests/message_protocol_test.c','-o','tests/build/message_protocol_test.exe')
    & gcc @kvWireArgs
    if ($LASTEXITCODE -ne 0) { throw 'Wire protocol compilation failed' }
    & .\tests\build\message_protocol_test.exe
    if ($LASTEXITCODE -ne 0) { throw 'Wire protocol validation failed' }
} finally { Pop-Location }
