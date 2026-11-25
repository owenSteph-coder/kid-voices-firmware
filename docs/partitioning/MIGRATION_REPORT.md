> Documento conservado de una etapa del desarrollo. Sus resultados y comandos corresponden a esa etapa; el estado actual se describe en el README principal. Se anonimizaron datos del entorno.

# Informe de migración — WIFI CONNECTIVITY V1

2026-11-24, America/Bogota. Migración y arranque: **PASS**.

## Resultado real

- ESP-IDF6.2, ESP32-S31, flash física y configurada16MiB; factory0x200000/2MiB.
- `idf.py build`: exit0, imagen1246544bytes, margen850608bytes.
- SHA256 binario: `1cf6731057181f093e5f1562f9a121200c7b83f213d73f90c1cd1813e3b1ab8a`.
- ELF: `73023636c319988ca580f4470bcef700e0d7c8ba3c06153488892fd8404ecb79`; prefijo leído en placa: `73023636c`.
- Banner `KID VOICES - WIFI CONNECTIVITY V1`; arranque desde0x200000 comprobado.
- ES8389 abierto una vez, registros verificados, TDM TX/RX16kHz4×16 y PA=1.
- LittleFS mounted=1/initialized=1,can_record=1,limit=5; 2 mensajes anteriores válidos.
- FS total983040B/usado196608B/libre786432B en la comprobación posterior.
- Sin reinicios inesperados durante la observación inicial de30s.
- Estado sin credenciales DISCONNECTED/configured=0/autoconnect=0 confirmado antes de aprovisionar.
- DHCP, registro HTTP y heartbeat: PASS en la placa, mediante entrada local oculta.
- Servidor local activo en `http://192.168.1.20:8000`; GET /health PASS.22tests PASS.
- Ocho suites nativas PASS: audio, voz, procesamiento, LittleFS, POSIX, red, HTTP y NVS.
- Kconfig derivó página MMU64KiB al seleccionar flash16MiB, según la regla oficial
  ESP32-S31; antes32KiB para flash2MiB. No se forzó el ajuste. Detalle en
  PARTITION_MIGRATION.md y final_audit.json; no hay otros cambios de valores
  sdkconfig frente al respaldo Wi-Fi previo. Código de audio/red/servidor intacto.


## Conectividad y concurrencia ejecutadas en placa

- DHCP: `192.168.1.20`; RSSI durante aprovisionamiento-31dBm.
- Health/registro/heartbeat HTTP200,rc=0,contract=OK. Intervalo30s.
- Mensaje anterior cargado desde LittleFS con CRC correcto y reproducido con
  escrituras I2S correctas mientras una petición HTTP concluía dentro de la reproducción.
- Servidor propio detenido y reiniciado: caída detectada, audio siguió funcionando
  offline, salud/registro/heartbeat recuperados automáticamente. SQLite conservado.
- Desconexión y reconexión manuales de Wi-Fi PASS. No equivale a apagar el AP.
- Memoria final con radio activa: MEM free_internal=140620 minimum=131272 largest=104448 task_stack_free=4692; MEM free_internal=140588 minimum=131272 largest=104448 task_stack_free=4692.
- Sin reinicios inesperados ni errores de I2S/overflow observados en ese intervalo.
- No se modificaron reglas del firewall ni se deshabilitó ningún perfil.

El primer intento HTTP falló porque PC192.168.1.20 y placa192.168.1.20 estaban
en redes diferentes. El usuario conectó el PC a la misma LAN; servidor actualizado
ahttp://192.168.1.20:8000. La contraseña Wi-Fi no se solicitó de nuevo; token rotado en RAM y enviado
al prompt oculto. El servidor guarda solo su hash. Hay registros saneados del
intento anterior y del correcto. Un bloqueo del supervisor Windows por herencia
de pipes se corrigió usando archivos de salida; la prueba completa se repitió
y pasó. No requirió modificar firmware ni reprogramar la placa.

## Grabación física supervisada con red activa

- Captura/normalización/guardado/reproducción: PASS por consola.
- `REC_DONE rc=0x0 samples=54560 bytes=109120 duration_ms=3410 peak=2178 RMS=117.59 RMS_dBFS=-48.90 saturated=0/54560 wall_ms=3418 reason=SET_release`.
- `SAVED id=000000000001-0000000000000003 samples=54560 duration_ms=3410 file_bytes=109200 CRC=OK committed=1`.
- Catálogo antes2/después3;
  los mensajes anteriores se conservaron. No se eliminó ninguno.
- HTTP superpuesto a captura: True;
  HTTP superpuesto a reproducción: True.
- RX DMA overflow observados: 0.
- Memoria: MEM free_internal=140872 minimum=131272 largest=104448 task_stack_free=4692; MEM free_internal=140864 minimum=131272 largest=104448 task_stack_free=4692.
- Audibilidad confirmada por usuario: PASS_USER_CONFIRMED.
- La prueba agregó únicamente el mensaje3; el catálogo previo de2 mensajes
  se conserva. Los2 mensajes del resumen de migración describen el estado
  inmediatamente posterior a flash, antes de esta grabación autorizada.

## Reinicio controlado con credenciales persistentes

HardReset normal, sin borrar ni cargar firmware: PASS. Se mantuvo ELF/factory16MiB,
audio TDM TX/RX, 3 mensajes válidos con sus IDs,
can_record=1 y configuración NVS. Autoconexión DHCP/registro/heartbeat PASS.
No sustituye una prueba de retirada física de alimentación ni una caída del AP.
Memoria posterior: MEM free_internal=141816 minimum=134172 largest=106496 task_stack_free=4692; MEM free_internal=141792 minimum=134172 largest=106496 task_stack_free=4692.

## Comprobación final de LAN

Tras volver el PC a la misma red se verificaron nuevamente health/heartbeat200,
servidor registrado, los3IDs válidos y COM6 liberado.
`WIFI state=CONNECTED configured=1 autoconnect=1 IP=192.168.1.20 RSSI=-38 failures=0 device=kv-000000000001 (SSID/password hidden)`.
`MESSAGES entries=3 limit=5 total=983040 used=307200 free=675840 initialized=1 overflow=0 unknown_files=0`.
`MEM free_internal=141332 minimum=130340 largest=106496 task_stack_free=4692`.
Mantener PC y ESP32 en esa LAN para conservar la comunicación. Cambiar la red del
PC no invalida las pruebas realizadas, pero deja inaccesible la URL configurada.


## Conservación y respaldo

Fuentes/config/build/dependencias/servidor: `C:\Kid_Voices\backups\wifi_connectivity_v1_before_migration_20261124_115105`.
17166archivos/676848526bytes; auditoría completa SHA256 e inventario PASS.
Manifiesto: `445239a194a9ca1b28fb0fa94500007810a6efd93f9a9d6d555d87f3896ab7c0`.

Flash completa y lectura comparativa: `C:\Kid_Voices\backups\wifi_flash_migration_20261124_124133`.
Ambas16MiB idénticas; SHA256 `83aa568a90a2d66ac884524dd059572a70d875069e6f379764b8c11bd42b39aa`.
Respaldos individuales y hashes: `backup_verified.json`. Plan de recuperación
prevalidado: `RECOVERY_PLAN.json`. No se necesitó ejecutar recuperación.
Método de adquisición por segmentos/digests detallado en PARTITION_MIGRATION.md.
Los intentos de lectura fallidos y respaldos históricos se conservaron.

Destino factory íntegramente FF antes de escribir; tabla anterior real coincidía
con la compilada. Tabla nueva con MD5 válido, alineada, sin solapamientos.

| Archivo | Escritura | Bytes | Borrado efectivo, final excluido |
|---|---:|---:|---|
| app | `0x200000` | 1246544 | `0x200000–0x331000` |
| bootloader | `0x2000` | 21536 | `0x2000–0x8000` |
| table | `0x8000` | 3072 | `0x8000–0x9000` |

Primero app nueva y verificación; después bootloader/tabla. Verificación de los
16MiB contra imagen esperada PASS: solo esos sectores cambiaron. NVS/PHY/app vieja
y resto de flash conservados durante la programación. LittleFS releído completo
y comparado byte a byte: SHA256 `c02029ddc09811e6b4a61a5e539a5a5eb446136969f0f3a587eae42dc57606e7`, idéntico al original.
No hubo erase-flash, formato, imagen FS ni eliminación de mensajes. La posterior
configuración de red sí puede escribir legítimamente su namespace NVS; no es
parte de los rangos de migración. No se modificó código del motor de audio.

## Evidencias y recuperación

- `C:\Kid_Voices\backups\wifi_flash_migration_20261124_124133\commands.jsonl`: comandos reales, argumentos y códigos de retorno.
- `WRITE_PLAN.json`, `FLASH_VERIFIED.json`, imágenes congeladas y hashes.
- `C:\Kid_Voices\validation_logs\wifi_board_20261124_133036`: arranque, storage/messages, wifi/server status, MEM y cierreCOM6.
- `C:\Kid_Voices\validation_logs\wifi_connectivity_v1_migration_20261124`: build, pruebas, servidor, aprovisionamiento saneado y validación de red.
- `WIFI_CONNECTIVITY_VALIDATION.json`: resultados estructurados y pendientes.
- `PARTITION_MIGRATION.md`: tabla, fuentes oficiales locales y recuperación limitada.

No restaurar la imagen completa sobre mensajes posteriores. Si falla un arranque
futuro, verificar primero los hashes y app antigua; restaurar solo bootloader y
tabla anteriores con el procedimiento documentado, preservando el LittleFS actual.

## Pendientes que requieren intervención física

Consultar `live_network_validation`, `physical_recording_validation`,
`reboot_persistence_validation` y `user_physical_confirmation` en JSON para cada
caso efectivamente ejecutado. Corte/restablecimiento real del AP y retirada física
de alimentación permanecen pendientes salvo evidencia explícita posterior.
La audibilidad depende de la confirmación del usuario, no de rc=0. No se
transmitieron grabaciones al servidor.
