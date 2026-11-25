> Documento conservado de una etapa del desarrollo. Sus resultados y comandos corresponden a esa etapa; el estado actual se describe en el README principal. Se anonimizaron datos del entorno.

# Migración autorizada a flash16MiB — WIFI CONNECTIVITY V1

Proyecto `C:\Kid_Voices\firmware`, ESP-IDF6.2, ESP32-S31, COM6.
Fecha local: 2026-11-24 (America/Bogota).

## Distribución

| Etiqueta | Tipo/subtipo | Inicio | Tamaño | Final excluido |
|---|---|---:|---:|---:|
| nvs | data/nvs | 0x9000 | 0x6000 | 0xF000 |
| phy_init | data/phy | 0xF000 | 0x1000 | 0x10000 |
| kv_messages | data/littlefs(0x83) | 0x110000 | 0xF0000 | 0x200000 |
| factory | app/factory | 0x200000 | 0x200000 | 0x400000 |

Flags=0, etiquetas y subtipos conservados. Datos alineados a4096bytes; aplicación
alineada a65536bytes. No hay solapamientos. La aplicación anterior permanece
sin asignar en0x10000..0x110000. No se borra ese rango ni0x400000..0x1000000.
Bootloader en0x2000 y tabla en0x8000, como la placa existente. Sin OTA.

`sdkconfig`: CONFIG_ESPTOOLPY_FLASHSIZE_16MB=y y
CONFIG_ESPTOOLPY_FLASHSIZE="16MB". No se cambia la frecuencia/modo de flash,
audio, ADC, TDM, BSP, GPIO, botones ni límites del catálogo.

ESP-IDF ajusta automáticamente los símbolos MMU derivados: página32KiB→64KiB,
CONFIG_MMU_PAGE_SIZE_32KB=y→n, CONFIG_MMU_PAGE_SIZE_64KB=n→y,
CONFIG_MMU_PAGE_MODE="32KB"→"64KB" y CONFIG_MMU_PAGE_SIZE=0x8000→0x10000.
La regla oficial está en `components/soc/esp32s31/Kconfig.mmu:10`:32KiB solo
si flash2MB; en su línea15 selecciona64KiB cuando no se usa flash1/2MB.
`components/soc/Kconfig:10` y `:17` derivan el modo y tamaño. No se forzó ese
ajuste ni se modificó el SDK. No hay otros cambios de valores sdkconfig frente
al respaldo Wi-Fi previo; detalle verificado en `final_audit.json`.

El bootloader oficial obtiene `bs->factory` del campo `partition->pos` de la tabla,
no de una dirección fija: `C:\Espressif\esp-idf-s31\components\bootloader_support\src\bootloader_utility.c`,
función `bootloader_utility_load_partition_table()` y `try_load_partition()`.
La tabla binaria se comprueba mediante su entrada MD5, alineación y límites.
esptool instalado reconoce explícitamente ESP32-S31 y valida las imágenes:
chipID, checksum y SHA256 anexado, además del tamaño de flash del encabezado.

## Respaldos previos verificados

- Fuentes/build/config/dependencias/servidor/venv:
  `C:\Kid_Voices\backups\wifi_connectivity_v1_before_migration_20261124_115105`.
  17166archivos,676848526bytes. SHA256 del manifiesto:
  `445239a194a9ca1b28fb0fa94500007810a6efd93f9a9d6d555d87f3896ab7c0`.
- Flash actual completa y segunda adquisición comparativa:
  `C:\Kid_Voices\backups\wifi_flash_migration_20261124_124133`.
  Ambas imágenes tienen16777216bytes y SHA256:
  `83aa568a90a2d66ac884524dd059572a70d875069e6f379764b8c11bd42b39aa`.
- Individuales: `nvs_before.bin`, `phy_init_before.bin`,
  `bootloader_before.bin`, `partition_table_before.bin`, `littlefs_before.bin`
  y `old_factory_before.bin`; tamaños/hashes en `backup_verified.json`.
- SHA256 LittleFS antes: `c02029ddc09811e6b4a61a5e539a5a5eb446136969f0f3a587eae42dc57606e7`.

Las imágenes completas se adquieren por segmentos: MD5 contra el dispositivo
verifica cada bloque; los bloques íntegramente FF se identifican por su digest.
La primera pasada puede reutilizar lecturas anteriores SOLO si coinciden con el
MD5 actual. La segunda relee todos los bloques no vacíos desde la placa.
Los archivos completos resultantes se comparan byte a byte y mediante SHA256.
Errores de transporte se descartan y reintentan como lecturas; no se aceptan
datos con digest distinto. Evidencias y segmentos se conservan, incluidos los
intentos interrumpidos. No se modificó flash durante la adquisición.

La tabla leída coincide con la tabla anterior compilada. El destino completo de
factory0x200000..0x400000 se comprobó FF. Hay datos previos fuera de ese rango;
por eso no se borra el resto del chip. Todos los respaldos históricos se conservan.

## Transacción y verificación

Procedimiento operativo: `C:\Kid_Voices\tmp\wifi_flash_migration.py`.
`WRITE_PLAN.json` enumera archivos congelados, SHA256, direcciones y sectores
efectivos; `RECOVERY_PLAN.json` valida la recuperación antes de programar.

1. Comparar de nuevo los16MiB actuales contra el respaldo antes de escribir.
2. Programar únicamente la nueva aplicación en0x200000; verificarla antes de
   alterar la tabla. El firmware viejo sigue recuperable en su ubicación.
3. Programar bootloader y tabla nuevos. Cada borrado se limita a los sectores
   ocupados por el archivo, sin solaparse con NVS/PHY/LittleFS/app anterior.
4. Verificar la imagen esperada de TODOS los16MiB: cambia únicamente la lista
   autorizada. Leer LittleFS completo y compararlo byte a byte con el respaldo.
5. Reiniciar y validar por consola el firmware, geometría, audio, catálogo y red.

Se usa esptool oficial con ESP32-S31,115200, `--no-stub` para las escrituras,
sin `erase-flash`, `--erase-all`, `--force`, imagen FS ni comandos de formato.
El stub oficial en RAM se utiliza solo para lecturas/verificaciones rápidas.
El encabezado16MB compilado se conserva mediante `--flash-size keep`.

Resultados reales: `MIGRATION_REPORT.md`, `WIFI_CONNECTIVITY_VALIDATION.json`,
`FLASH_VERIFIED.json`, `commands.jsonl`, registros de consola y hashes del respaldo.
El plan no equivale por sí mismo a una migración ejecutada.

## Recuperación previamente comprobada

Solo si falla el arranque nuevo: detener pruebas y conservar logs. Verificar
primero que `old_factory_before.bin` sigue coincidiendo con0x10000..0x110000,
y los SHA256 de los archivos de recuperación. Respaldar el LittleFS actual.

Restaurar EXCLUSIVAMENTE `bootloader_before.bin` en0x2000 y
`partition_table_before.bin` en0x8000. Sus rangos exactos son0x2000..0x8000 y
0x8000..0x9000. Los encabezados originales2MB se conservan. Validar luego ambas
lecturas, app antigua, NVS/PHY y LittleFS idéntico antes de reiniciar.

```powershell
# Solo como recuperación ante fallo, después de revisar RECOVERY_PLAN.json:
& 'C:\Users\USER\.espressif\python_env\idf6.2_py3.13_env\Scripts\python.exe' `
  C:\Kid_Voices\tmp\wifi_flash_migration.py recover
```

El helper toma la carpeta de respaldo de `validation_logs/active_wifi_migration.txt`.
No restaurar una imagen física completa encima de mensajes más recientes.
No borrar ni regrabar la aplicación vieja para esta recuperación. Verificar el
banner MESSAGE STORAGE V1 y los mensajes conservados después del reinicio.

Para recuperar fuentes sin sobreescribir el proyecto actual, copiar el respaldo
a una carpeta nueva y compilar con `-B build_restored` (el build archivado tiene
rutas absolutas). Esto no restaura mensajes ni cambia por sí mismo la placa.
