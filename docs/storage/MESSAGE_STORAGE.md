> Documento conservado de una etapa del desarrollo. Sus resultados y comandos corresponden a esa etapa; el estado actual se describe en el README principal. Se anonimizaron datos del entorno.

# Kid Voices — almacenamiento permanente V1

> Documento histórico de la fase de almacenamiento. Desde la migración autorizada
> WIFI CONNECTIVITY V1 (2026-11-24), flash configurada16MiB y factory en0x200000/2MiB.
> LittleFS/NVS/PHY conservan sus offsets. Las direcciones de carga antiguas de este
> documento no deben usarse para el firmware Wi-Fi. Consultar
> [PARTITION_MIGRATION.md](../partitioning/PARTITION_MIGRATION.md) y [MIGRATION_REPORT.md](../partitioning/MIGRATION_REPORT.md).

## Base protegida y estado

El usuario validó físicamente VOICE RECORDING V2: captura, reproducción y volumen
adecuados. Antes de modificar se creó el respaldo completo
`C:\Kid_Voices\backups\voice_recording_working_v2`: fuentes, configuración,
componentes instalados, lock, binarios, build, configuración del workspace y
verificador SHA256. PASS: 12759 archivos / 495048231 bytes.
Manifiesto SHA256:
`886d3fbd2d07a966e3dd4ddfe2b3bee540644feb4073cf70a7ed6ce7c0a5aced`.
Los respaldos anteriores permanecen intactos. No se detectó repositorio Git.

Versión nueva: `KID VOICES - MESSAGE STORAGE V1`, proyecto
`kid_voices_message_storage`, versión 1.0.0. Compilado con SDK local 6.2.0,
target `esp32s31`. No se ejecutó flash ni se declara validado físicamente el
almacenamiento. Todo está en el proyecto principal, no en la variante TDM histórica.

## Elección del medio

| Alternativa | Evaluación para el prototipo |
|---|---|
| NOR del módulo + LittleFS | Elegida: sin accesorios, wear levelling, operaciones atómicas, VFS y componente gestionado |
| NOR + FATFS/wear levelling | Compatible IDF/S31 y útil para FAT intercambiable; exige más protección de operaciones ante cortes para este caso |
| NOR + SPIFFS | Soportado por BSP; mantenimiento y ocupación menos favorables para esta colección |
| NVS | Adecuado para configuración; no elegido para varios WAV de 160 kB |
| microSD + FATFS | Placa/BSP compatibles; no consta tarjeta instalada ni capacidad/vida útil. No se inicializa |
| SPI NAND opcional | No poblada por defecto; comparte interfaz con microSD, requiere cambios físicos |
| PSRAM | Volátil; no resuelve persistencia. Continúa deshabilitada |

La guía indica 16 MB flash / 16 MB PSRAM. El firmware anterior configuraba
**2 MiB**: se conserva esa configuración. `kv_storage:geometry()` consulta
`esp_flash_get_size()` y `esp_flash_get_physical_size()` y exige que ambas cubran
el rango. La capacidad física real se registra al arrancar; no se midió en esta tarea.

La resistencia exacta depende del chip de flash real, aún no identificado. No se
promete un número de ciclos. LittleFS distribuye desgaste; la NOR conserva vida
limitada. Se escribe una vez al finalizar la grabación, nunca durante captura.
Para uso intensivo futuro, identificar flash/desgaste y evaluar microSD o una
partición mayor, previa copia de datos y autorización del cambio.

## Particiones, capacidad y autorización

| Nombre | Offset | Tamaño | Cambio |
|---|---:|---:|---|
| nvs | 0x9000 | 0x6000 | Ninguno |
| phy_init | 0xF000 | 0x1000 | Ninguno |
| factory | 0x10000 | 0x100000 | Ninguno |
| kv_messages, data/littlefs 0x83 | 0x110000 | 0xF0000 | Nuevo, zona antes no asignada |

Los tres registros anteriores de la tabla binaria coinciden byte por byte con V2.
No hay OTA ni cambia el tamaño de aplicación. `sdkconfig` selecciona
`partitions_storage.csv`. En IDF 6.2 las selecciones personalizadas no llevan el
comentario `# default:` para evitar que Kconfig restablezca el nombre por defecto.
Solo cambian opciones de tabla y se añaden las de LittleFS; audio queda igual.

Capacidad: 983040 bytes, 960 KiB. Un WAV de 5 s: 160000 PCM + 80 metadatos =
160080 bytes. Presupuesto por mensaje, redondeado a bloques 4096: 163840 bytes.
Reserva para metadatos/copy-on-write: 65536 bytes. Límite
`min(10, floor((total-65536)/163840))` = **5 mensajes**. Se mantiene aunque los
mensajes sean cortos. Antes de grabar se exige espacio para 5 s; antes de guardar
se comprueba el tamaño real. Corruptos e incompletos cuentan; no hay expulsión.
LittleFS informa bloques usados, no solo suma de contenidos.

La nueva entrada no demuestra que el rango no contenga datos de otro programa.
Por eso no se escribe una imagen FS durante flash ni se formatea al fallar montaje:
`format_if_mount_failed=false`, `grow_on_mount=false`. No se tocó memoria de la placa.

Primera inicialización: `init-storage`, vista previa, `confirm init TOKEN` antes
de 30 s. Se comprueba etiqueta/tipo/offset/tamaño, límites de flash y ausencia de
cifrado. Se lee TODO el rango y se exige `0xFF` antes de llamar
`esp_littlefs_format()`. Si hay contenido se rechaza, sin borrar. Un volumen ya
montado solo crea contador si está vacío. No hay formato forzado ni erase-all.
La confirmación es una decisión explícita en placa sobre un rango concreto.

Una interrupción durante el primer formato/contador puede dejar contenido sin
volumen/contador recuperable. Se falla de forma cerrada: conservar una lectura
del rango y solicitar autorización antes de cualquier recuperación destructiva.
No se borra automáticamente para repararlo. Si falta almacenamiento, la referencia
incorporada sigue disponible; la captura persistente se rechaza antes de iniciarse.

## Arquitectura

| Módulo | Responsabilidad |
|---|---|
| kv_storage.c/.h | Geometría, montaje, espacio y formato confirmado de medio vacío |
| kv_fs.h / kv_fs_posix.c | E/S VFS, creación exclusiva, transferencias parciales, fsync, rename |
| kv_wav.c/.h | Escáner RIFF compartido con voz incorporada, generador y CRC32 |
| kv_message_manager.c/.h | Catálogo, IDs, contador, guardar/recuperar/listar/seleccionar/cargar/borrar/exportar |
| kv_message_service.c/.h | Integración, logs y confirmaciones |
| kv_storage_commands.c/.h | Parser y tokens independientes del hardware |
| kv_console.c/.h | REPL oficial esp_console_new_repl_stdio; solicitudes a cola, historial solo RAM |

Un único propietario en `kv_audio` controla códec, I2S y archivos. Captura →
procesamiento V2 → guardado → MESSAGE_READY. Consola/callbacks nunca escriben
archivos ni acceden al PCM. Durante carga se reserva PLAYING antes de leer y SET
puede pedir parada. Durante otros trabajos una bandera protegida consume los
gestos iniciados mientras está ocupado, incluida su liberación.

Los estados públicos siguen IDLE/RECORDING/MESSAGE_READY/PLAYING/ERROR. Se reconstruye
el catálogo al arrancar, sin autoplay. Una grabación crea otro archivo; nunca
reemplaza mensajes anteriores. Si guardar falla no se anuncia SAVED y sigue
disponible el último válido. El PCM nuevo no guardado no se ofrece como persistente.
Los errores de FS no cierran el códec ni escriben registros de audio.

La carga valida el archivo entero y reutiliza el único buffer PCM de 160000 bytes.
No vuelve a normalizar ni escalar. Se conserva el motor V2, `[0,0,muestra,0]`,
TDM Philips 4×16 / 16 kHz, pico ≤16384, rampas20ms, volúmenes60–86, PGA24,5dB,
registros/mute/PA y apertura única. No se accede a flash durante reproducción/captura.

## WAV, IDs y protección ante interrupciones

ID: 12 hex de MAC + `-` + secuencia64 en 16 hex. `esp_read_mac()` solo obtiene
identidad, sin iniciar Wi-Fi. Orden por secuencia, sin necesitar RTC. `sequence`
contiene magic/MAC/secuencia/CRC. Se actualiza por `sequence.next` + fsync + rename
ANTES de crear el mensaje. Reiniciar o borrar mensajes no reutiliza IDs.
Un borrado externo de todo el volumen eliminaría la garantía histórica; la consola
no tiene esa operación. La API permite lectura acotada del WAV completo para futura
comunicación, sin implementar red.

WAV: cabecera44B RIFF/fmt/data; PCM little-endian mono16/16000; chunk `kvmd`36B
(cabecera8 + payload28), con versión, MAC, secuencia, longitud PCM y CRC32 IEEE.
CRC cubre todo el archivo salvo los cuatro bytes del CRC. El chunk adicional es
RIFF válido y lectores comunes lo omiten. Se comprueba con `wave` y `zlib` Python.
CRC detecta corrupción accidental, no autentica frente a modificaciones maliciosas.

Secuencia de guardado: reservar ID → crear `ID.part` O_EXCL → header/PCM/footer
en bloques≤1024B → fsync/close → validar formato/ID/CRC/pico≤16384 → rename atómico
`ID.wav` → reconstruir catálogo → SAVED. Un `.part` nunca se reproduce, aunque
parezca completo. Ambos sufijos para el mismo ID: DUPLICATE. WAV inválido: CORRUPT.
No se reparan ni borran silenciosamente. Un contador temporal válido se recupera;
contador dañado/atrasado bloquea escrituras. Archivos/IDs ajenos bloquean captura,
sin borrarlos. La reproducción revalida CRC y límites antes de utilizar PCM.

## Consola

`messages`: ID, VALID/INCOMPLETE/CORRUPT/DUPLICATE, tamaño y duración.
`storage`: además capacidad/configuración. `select ID`: selección para `play`;
`play ID`: explícito. MODE corto siempre el último válido.
`delete ID` solo vista previa; `confirm delete ID TOKEN` antes de30s elimina
los sufijos de ese ID. Se rechazan token incorrecto/vencido/reutilizado y rutas
externas. `cancel` o reiniciar invalida la confirmación. API interna de borrado
sin diálogo, pero su único acceso serial exige confirmación. Los comandos se
rechazan mientras hay otro trabajo activo.

## Compilación, pruebas y memoria

Build: PASS, ESP-IDF6.2 / esp32s31. Imagen 502560B (`0x7AB20`), 52% app libre.
Binario: `C:\Kid_Voices\firmware\build\kid_voices_message_storage.bin`.
Hashes exactos y comparación con V2: MESSAGE_STORAGE_VALIDATION.json.
Salida de pruebas y comandos ejecutados: `tests/MESSAGE_STORAGE_RESULTS.md`.

Archivos modificados: README.md, VOICE_RECORDING_V2.md, CMakeLists.txt,
sdkconfig, dependencies.lock, main/CMakeLists.txt, main/idf_component.yml,
main/hello_world_main.c, main/kv_audio.c/.h, main/kv_audio_pcm.c y tests/run_native.ps1.
Añadidos: los módulos de la tabla de arquitectura, partitions_storage.csv,
MESSAGE_STORAGE.md, MESSAGE_STORAGE_VALIDATION.json, tests/storage_test.c,
tests/storage_posix_test.c, tests/verify_storage_build.py y este registro de pruebas.
El gestor instaló managed_components/joltwallet__littlefs; componentes previos
conservan sus versiones. No se modifica la variante experimental histórica.

`tests/run_native.ps1`: PASS, GCC WinLibs C11 Wall/Wextra/Werror/pedantic.
Se conservan las tres suites de audio: 100000 transiciones, truncaciones WAV,
RX0/TX, rampas/cancelación, normalización/DC/ruido/saturación, duración y30 mensajes
aleatorios de5s. `tests/verify_storage_build.py`: funciones críticas de audio y
fuentes protegidas iguales a V2, mismas versiones/hashes previos, particiones
conservadas, nuevo ID en imagen y WAV válido con Python.

Almacenamiento sobre núcleo LittleFS2.11 instalado y NOR simulada983040B,
block4096/read128/prog128/cache512/lookahead128/cycles512. Pruebas:
WAV/CRC, guardar/leer/reiniciar, selección/borrado/IDs, cinco mensajes completos
sin expulsión, corrupción/incompletos/duplicados/archivos ajenos. Se prueban367
puntos de fallo por guardado5s, antes y con programación/borrado parcial:
**734 casos**. El mensaje previo conserva integridad; el nuevo solo se reproduce
si está completo y válido. Seis cortes durante primera inicialización de contador.
No se simula cada comportamiento eléctrico posible ni fallos de alimentación
fuera del modelo; se requiere validación física de persistencia/cortes.

El backend POSIX de producción se prueba en archivos reales Windows: transferencias
parciales/cero bytes, errores read/fsync/rename, reinicio y protección de rutas.
Se prueban ID/token/vencimiento/uso único de confirmaciones.

DIRAM estática75878B (V2:67744; +8134). Libre según enlace427866B ANTES de heap;
no es memoria dinámica libre medida. Buffer PCM160000B reutilizado, sin segunda
copia; catálogo1872B, confirmación56B y contexto POSIX200B estáticos. Pila audio
existente6144B, REPL nueva4096B más TCB/historial. LittleFS añade caches512 y
lookahead128 más estructuras y caches de archivos. DMA conserva unos7680B de
muestras más descriptores. Los buffers de E/S1024B viven en la pila existente.
Estimación heap adicional:6–12KiB, a medir en placa; no se activa PSRAM. Arranque:
free_internal; cada trabajo: Worker stack minimum free. Revisar margen con volumen lleno.

## Validación física y reversibilidad

Carga manual y primera inicialización: README. Conservar una lectura de los2MiB
antes de cargar. `flash_args` incluye bootloader0x2000, tabla0x8000 y app0x10000;
no incluye datos0x110000. No ejecutar erase-flash ni cargar imagen FS vacía.
Volver a V2 usando los binarios del respaldo no necesita borrar los mensajes;
su tabla antigua solo dejará de exponer la nueva partición.

1. Confirmar nuevo ID, TX/RX y ES8389 sin discrepancias. MODE largo debe conservar
   calidad V2 al mismo volumen antes de inicializar almacenamiento.
2. Revisar flash física/configurada y geometría. Inicializar con confirmación.
   Ante REFUSED, detener y preservar el rango; no forzar formato.
3. Grabar1s y5s; comprobar REC_RAW/REC_PROCESSED, SAVED/CRC, tamaño80+2*muestras,
   MODE corto y calidad. Nunca más de80000 muestras.
4. Reiniciar y luego cortar alimentación normalmente FUERA de escrituras. Deben
   persistir ambos ID, duración y PCM, con Recover:OK initialized=1.
5. Probar select/play ID y MODE corto: selección serial y último son independientes.
6. SET durante reproducción no inicia captura. Referencia, VOL y límite5s funcionan.
   Volumen de arranque60; no se persiste el ajuste VOL.
7. Llenar cinco mensajes y rechazar sexto sin borrado. Probar delete sin confirmar,
   token erróneo/vencido/cancel: datos intactos. Confirmar uno y reiniciar: solo ese
   ID desaparece y queda espacio. IDs nuevos no deben reutilizar el borrado.
8. Pruebas de corte durante escritura SOLO con mensajes desechables y lectura de
   respaldo; no interrumpir primer formato. Puede perderse el nuevo o quedar
   INCOMPLETE, pero anteriores deben seguir válidos. Limpiar incompletos solo por ID
   y confirmación. Si no monta, conservar imagen; nunca autoformatear.

Guardar logs Recover/storage/messages/SAVED/STORED PLAY/DONE y margen de pila.
No declarar validación física antes de recibir resultados del usuario.

## Fuentes primarias y código instalado

- [Guía oficial V1.1](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32s31/esp32-s31-korvo-1/user_guide.html): flash/PSRAM, microSD, NAND opcional.
- [Sistemas de archivos ESP32-S31](https://docs.espressif.com/projects/esp-idf/en/latest/esp32s31/api-guides/file-system-considerations.html): LittleFS/FATFS/SPIFFS/NVS.
- [LittleFS1.23.1](https://components.espressif.com/components/joltwallet/littlefs/versions/1.23.1/readme): dependencia gestionada y configuración.
- [LittleFS upstream](https://github.com/littlefs-project/littlefs): copy-on-write, fsync y operaciones atómicas.
- Instalado: `managed_components/joltwallet__littlefs/include/esp_littlefs.h`,
  `src/esp_littlefs.c`, `idf_component.yml` (IDF≥5.0, sin excluir S31), `src/littlefs/`.
- BSP1.1.0: `src/bsp_storage.c`, APIs bsp_sdcard_* y bsp_spiffs_*; no se invocan.
- SDK6.2: `components/console/esp_console.h`, ejemplo oficial
  `examples/system/console/basic/main/console_example_main.c`,
  `components/partition_table/partitions_singleapp.csv`, `esp_flash.h`.

Se verificaron firmas en componentes instalados. Se añade solo LittleFS1.23.1;
USB se fija en1.6.0 para impedir actualización transitiva ajena. Versiones y hashes
previos coinciden con V2; el registro solo normalizó una URL con barra final.
