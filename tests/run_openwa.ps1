$ErrorActionPreference='Stop'
Push-Location (Split-Path $PSScriptRoot -Parent)
try {
    New-Item -ItemType Directory -Path tests/build -Force | Out-Null
    @'
*endfile:
crtend.o%s

'@ | Set-Content -LiteralPath tests/build/no_manifest.specs -Encoding ASCII
    $kvArgs=@('-specs=tests/build/no_manifest.specs','-std=c11','-Wall','-Wextra','-Werror','-pedantic','-static',
        '-O2','-flto','-fwhole-program','-ffunction-sections','-fdata-sections','-Wl,--gc-sections','-Imain','-Itests/openwa_host','-Itests/http_host',
        'main/kv_wav.c','main/kv_msg_journal.c','tests/openwa_controls_test.c','-o','tests/build/openwa_controls_test.exe')
    & gcc @kvArgs
    if ($LASTEXITCODE -ne 0) { throw 'OpenWA controls test compilation failed' }
    & .\tests\build\openwa_controls_test.exe
    if ($LASTEXITCODE -ne 0) { throw 'OpenWA controls test failed' }
    $kvJson='managed_components/espressif__cjson/cJSON'
    $kvWireArgs=@('-specs=tests/build/no_manifest.specs','-std=c11','-Wall','-Wextra','-Werror','-pedantic','-static','-Imain',"-I$kvJson",'-DCJSON_HIDE_SYMBOLS',
        'main/kv_wav.c','main/kv_msg_journal.c','main/kv_msg_protocol.c','main/kv_net_protocol.c',"$kvJson/cJSON.c",'tests/message_protocol_test.c','-o','tests/build/message_protocol_test.exe')
    & gcc @kvWireArgs
    if ($LASTEXITCODE -ne 0) { throw 'OpenWA wire test compilation failed' }
    & .\tests\build\message_protocol_test.exe
    if ($LASTEXITCODE -ne 0) { throw 'OpenWA wire test failed' }
} finally { Pop-Location }
