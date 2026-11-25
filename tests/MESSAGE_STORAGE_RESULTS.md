# Resultados ejecutados — MESSAGE STORAGE V1

Entorno: Windows, GCC WinLibs para pruebas nativas; ESP-IDF 6.2.0 y toolchain
riscv32-esp-elf para firmware esp32s31. Sin placa, flash ni borrado físico.

Comando ejecutado desde `C:\Kid_Voices\firmware`:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tests/run_native.ps1
```

Resultado: exit code 0. Salida final de cada conjunto:

```text
PASS: embedded voice, all truncations, RIFF padding, rejected formats, right slot, fade and cancellation bounds
PASS: voice states, stop consumption, busy gestures, 100000 transitions, 5s/160000-byte bound, RX0 extraction, saturation, RAM playback attenuation and TX packing
REF_WAV native: peak=16384 RMS=1762.65 RMS_dBFS=-25.39 DC=0.001
LOW voice: RAW RMS=400.02 processed=2896.31 gain=7.240 peak=5792
BACKGROUND: mode=stationary_limited gain=2.000 RAW RMS=231.44 processed=462.84
PASS: low/high level, sustained voice, silence, noise, clipped/asymmetric PCM, DC, RMS/peak/gain bounds, full PCM16 alphabet, duration, replay, invalid sizes and 30 full-length random messages
PASS WAV round-trip/CRC/reboot/export/select/delete/monotonic IDs/PCM limits
PASS five full messages/no eviction/corrupt header/duplicate/incomplete/unknown data protection
PASS power loss at EVERY 367 program/erase/sync boundary + torn program/erase (734 cases); old message preserved, no ID reuse
PASS first initialization cuts at 6 boundaries; recover committed counter or fail closed
PASS serial parse/path rejection/delete token/expiry/single use/init confirmation
STORAGE PASS: 61466049 checks; actual LittleFS 2000b, flash=983040
PASS production POSIX backend: real files, partial transfers, zero writes, read/sync/rename failures, restart, path protection
```

El contador grande incluye comprobaciones por byte de la simulación NOR; no
representa millones de casos independientes. Los casos de interrupción son 734 + 6.

Verificación adicional: `python tests/verify_storage_build.py`, exit code 0.
Comprueba WAV con `wave`/`zlib`, binario, target, SDK, configuración y conservación
de funciones críticas/archivos de audio, dependencias y particiones anteriores.
Resultado y hashes: `../MESSAGE_STORAGE_VALIDATION.json`.

Compilación: `idf.py build` / `idf.py size`, exit code 0.

```text
Project build complete.
kid_voices_message_storage.bin binary size 0x7ab20 bytes.
Smallest app partition is 0x100000 bytes. 0x854e0 bytes (52%) free.
DIRAM: used=75878, remaining=427866 bytes (before heap allocations).
```

Los avisos de Kconfig sobre literales deprecados pertenecen al SDK. No quedaron
errores de compilación. Los logs completos de build están en `../build/log/`.

Respaldo V2 verificado otra vez después de implementar: PASS, 12759 archivos,
495048231 bytes, manifiesto
`886d3fbd2d07a966e3dd4ddfe2b3bee540644feb4073cf70a7ed6ce7c0a5aced`.

Pendiente: flash manual, montaje/formato confirmado, persistencia real tras
reinicio/corte, pruebas de controles/volumen/calidad de audio, medición de heap y
margen de pila, y cortes físicos con mensajes desechables. No se considera
físicamente validada esta fase por el hecho de pasar simulaciones.
