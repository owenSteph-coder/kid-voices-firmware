> Documento conservado de una etapa del desarrollo. Sus resultados y comandos corresponden a esa etapa; el estado actual se describe en el README principal. Se anonimizaron datos del entorno.

# Kid Voices — grabación y reproducción de voz V1

## Alcance y protección de la base

Se implementa captura del micrófono integrado, mensaje mono en RAM y reproducción
con el motor existente. Identificador: **KID VOICES - VOICE RECORDING V1**.
No se ejecutó flash. La captura y la combinación con RX aún no están validadas
físicamente. AUDIO SOLUTION V1 sí tiene validación física del usuario.

Se leyó `AUDIO_WORKING_V1.md` y se verificó íntegramente el respaldo
`C:\Kid_Voices\backups\audio_working_v1`: PASS, 12699 archivos.
No se escribe en él. No se cambian `sdkconfig`, el lock, el manifiesto,
los componentes instalados, `kv_buttons`, el asset de referencia ni la variante
experimental independiente. BSP 1.1.0, codec_dev 1.5.11, button 4.2.3, IDF 6.2.

## Micrófono, ADC y slots

El esquema Espressif V1.1, hoja 4 `04_Audio`, muestra dos micrófonos analógicos
LMA3729T381-OY3S (U6/U7), alimentados por Aud_3V3 mediante R34/R36.
Se selecciona **MIC1/U6**: OUT → R35 → ES_MIC1P → C34 → U5 pin24;
su retorno ES_MIC1N entra por C35 a pin23. U7 llega a MIC2 por C39/C42.
Se utiliza la entrada diferencial MIC1 del controlador oficial, sin cambiar la
alimentación de los micrófonos ni añadir escrituras analógicas manuales.

`esp_codec_dev_set_in_gain(codec, 24.0f)` configura ambos PGA. El driver instalado
trunca la API a entero y su tabla convierte 24 en **24,5 dB**, código `0xA`.
Con su selector diferencial `0x10`, se esperan `0x72/0x73 & 0x7F == 0x1A`.
No hay AGC añadido ni incremento automático. El setter oculta errores de escritura
internos; por eso se verifica la lectura real de ambos registros.

La configuración oficial conservada usa ADC serial TDM, PCM16 Philips normal,
sin DMIC ni mezcla cruzada. `no_dac_ref=false` se mantiene: el driver habilita
la referencia DAC en la salida serial. Esa referencia **no** se elige para grabar.
La figura 2e del ES8389 ordena las palabras temporales CH1, CH3, CH2, CH4:
la primera de WS bajo corresponde al primer canal ADC. Se selecciona **RX slot0
(ADC1/MIC1)**, independiente de **TX slot2 (DAC derecho)**.
Las estadísticas de los cuatro slots permiten contrastarlo en la placa; no se
selecciona automáticamente el slot de mayor energía ni se mezcla una referencia.

## Un único códec y un único propietario del bus

`kv_audio.c:initialize()` crea un par TX/RX I²S0, una interfaz de datos y una sola
instancia ES8389. El dispositivo se abre una vez como `ESP_CODEC_DEV_TYPE_IN_OUT`,
con modo de códec BOTH. No se llama la fábrica STD del BSP ni se crea un segundo
códec para micrófono. Los pines proceden de las macros BSP; RX usa `BSP_I2S_DSIN`.

Se conserva TX: 16 kHz, cuatro slots de 16 bits, máscara F, Philips desplazado
un bit, WS normal de 32 ciclos, MSB primero, alineación izquierda, BCLK 64fs
(1,024 MHz), MCLK externo NC. RX usa el mismo formato y reloj compartido.
Ambos canales se inicializan y habilitan antes de abrir el dispositivo; la apertura
puede reconfigurarlos al mismo formato. `verify_state()` comprueba ambos después.
No hay reaperturas ni reconfiguraciones al cambiar entre grabación y reproducción.

RX permanece activo para conservar coherencia con el adaptador codec_dev.
Fuera de captura sus datos se descartan: su cola DMA puede sobrescribirse.
Al comenzar se drenan 50 ms de datos, más que el backlog nominal de 30 ms.
Solo después se almacenan muestras y se cuentan desbordamientos. El callback ISR
solo incrementa un contador protegido, sin logs, asignaciones ni operaciones I²C.
Un desbordamiento durante captura invalida la operación y lleva a ERROR.

`read_exact()` comprueba retorno y longitud de cada lectura de 5 ms, con timeout
de 20 ms. Durante captura DAC queda silenciado; TX mantiene reloj y envía ceros.
Las aplicaciones de captura y reproducción son excluyentes aunque el bus sea duplex.

## Estados, botones y memoria compartida

`kv_voice_state.c` es lógica portable, probada en el host. El acceso de la tarea
de botones y la tarea de audio se protege con una sección crítica breve.
El motor reserva el estado antes de encolar una solicitud; una cola de profundidad
1 y una sola tarea ejecutan todo el I²C, RX y TX. No se hace audio en callbacks.

| Estado / evento | Resultado |
|---|---|
| IDLE o MESSAGE_READY + SET down | RECORDING; reemplaza el mensaje previo |
| RECORDING + SET up o límite | Termina; MESSAGE_READY si hay muestras, IDLE si está vacío |
| Reposo + MODE corto | PLAYING del mensaje o aviso de que no existe |
| Reposo + MODE largo 1500 ms | PLAYING de referencia, sin reproducción adicional al soltar |
| PLAYING + SET down | Solicita parada con rampa; consume el gesto hasta soltar SET |
| Reproducción terminada | MESSAGE_READY si existe mensaje, IDLE en caso contrario |
| Error de memoria, registros, lectura/escritura o cola | ERROR, mute/cierre y reinicio requerido |

Mantener SET después del límite no vuelve a grabar. Los gestos MODE iniciados
ocupado se ignoran aun si se sueltan después de acabar. VOL solo selecciona en
reposo. El nivel seleccionado y el último aplicado son distintos: grabar después
de VOL verifica el volumen aplicado y no altera el DAC. El error conserva los
botones operativos, pero impide nuevas operaciones de audio.

## Buffer y reproducción

`kv_record_buffer` recibe bloques intercalados, valida alineación de frames,
capacidad y slot antes de escribir; extrae un solo PCM16 por frame. Límite absoluto:
**80000 muestras = 160000 bytes = 5 s a 16 kHz**. También se aplica un plazo de
cinco segundos al bucle de captura; la duración puede ser ligeramente menor por
planificación. Hay latencia inicial de verificación/drenaje y hasta una lectura
en curso al soltar. `REC_START` indica cuándo comenzar a hablar.

La asignación se verifica; se prefiere PSRAM solo si ya está habilitada, con
fallback a RAM interna. En el sdkconfig conservado PSRAM está deshabilitada,
aunque la guía de la placa indique 16 MB físicos. No se activa ni se asume usable.
El monitor muestra memoria libre, mayor bloque contiguo y resultado de arranque.
Un fallo produce ESP_ERR_NO_MEM y ERROR, sin accesos a un buffer nulo.

Se registra el número de muestras/bytes, duración, pico, RMS lineal y dBFS,
muestras no nulas y saturación de cada slot. Saturación significa magnitud ≥32760.
Se almacena PCM16 sin normalización ni cabecera. Un mensaje nuevo reemplaza el
anterior y reiniciar lo pierde. No se utilizan archivos, microSD ni red.

La reproducción reutiliza `playback`, `kv_pcm_pack_right`, `kv_pcm_envelope`,
`write_exact` y el drenaje de silencio. Se conservan rampas de 20 ms, volumen
manual 60–86, ganancia de hardware, PA y mute DAC documentado. Para un mensaje
capturado cuyo pico supere 16384, se aplica atenuación uniforme antes de la rampa;
se mantienen los demás mensajes a ganancia unidad. No se amplifica automáticamente
el ruido ni se recorta deliberadamente la voz. La fuente WAV de referencia sigue intacta.

## Registros comprobados en tiempo de ejecución

| Registro / máscara | Esperado | Función |
|---|---|---|
| 02 / C0 | 40 | Reloj interno derivado de BCLK |
| 05, 06 / FF | 45, 24 | Coeficientes oficiales para 16k / 64fs |
| 20 / FF | 60 | ADC PCM16, Philips, ambos canales sin mute |
| 23 / F7 | 80 | Serial TDM, analógico, fuentes normales; ignora reservado bit3 |
| 26, 27, 28 / FF | BF | Ganancias digitales ADC conservadas |
| 2A / F0, 2B / C0 | 00, 00 | Slot inicial y ALC deshabilitado |
| 64 / BF | 8F | Referencia, ADC y PGA habilitados; ignora reservado bit6 |
| 72, 73 / 7F | 1A | Entrada diferencial y PGA 24,5 dB |
| 40 / FF | 63 reposo, 60 reproducción | Mute DAC existente |
| 44 / 3F, 45 / EF | 00, 03 | Ruta y escala DAC existentes |
| 46, 47 / FF | Tabla 9E–B8 | Volumen seleccionado para reproducir |
| 49 / 70, 61 / E0 | 00, E0 | Slot DAC y polarización existentes |
| F0 / 0C | 08 | Referencia DAC añadida a ADC; sin loopback ADC hacia DAC |

También se leen 69, F1 y F4 como diagnóstico, y se comprueban dirección y nivel
del PA mediante `BSP_POWER_AMP_IO`. La aplicación solo escribe directamente el
mute DAC documentado de la base; las nuevas ganancias se aplican por la API.
Estas son verificaciones implementadas, no lecturas observadas en la placa en esta entrega.

## Memoria estimada

| Uso | Bytes |
|---|---|
| Mensaje mono, una asignación | 160000 |
| DMA nominal TX + RX, 2 × 3 × 160 × 4 × 2 | 7680 |
| Bloque compartido RX/TX, 80 × 4 × 2 | 640 |
| Pila de la tarea de audio, ya existente | 6144 |

Subtotal de esos recursos: 174464 bytes, más descriptores, colas, estructuras,
otras tareas y heap del SDK. El incremento principal sobre la base es 160000
bytes más aproximadamente 3840 bytes de DMA RX y sus estructuras. No se asignan
640000 bytes para los cuatro canales: se descartan por bloques. La disponibilidad
real y el mayor bloque libre se comprueban en la placa al inicializar.

`idf.py size` informa 67544 bytes de DIRAM estática (de 503744) y 436200 bytes
restantes según el enlace, antes de asignaciones dinámicas y pilas del sistema.
No equivale al heap libre durante la ejecución ni garantiza un bloque contiguo:
esa comprobación se hace mediante `heap_caps_*` y el retorno de la asignación.

## Archivos de esta fase

- Modificados: `main/kv_audio.c/.h`, `main/hello_world_main.c`, `CMakeLists.txt`,
  `main/CMakeLists.txt`, `tests/run_native.ps1` y `README.md`.
- Añadidos: `main/kv_voice_state.c/.h`, `main/kv_record_buffer.c/.h`,
  `tests/voice_recording_test.c`, este documento y `VOICE_RECORDING_VALIDATION.json`.
- El helper `main/kv_audio_pcm.c/.h`, los botones y el WAV de referencia conservan
  exactamente sus hashes de la base. Los binarios generados están en `build`.

## Validación sin placa y binario

Compilación ESP-IDF 6.2 para esp32s31: correcta, sin errores de compilación.
Los avisos de Kconfig por literales obsoletos pertenecen al SDK conservado.
No se actualizaron dependencias ni configuración para eliminarlos.

`tests/run_native.ps1` compila con `-Wall -Wextra -Werror -pedantic` y pasó:

- Pruebas anteriores de WAV real, todos los truncamientos, chunks con padding,
  formatos rechazados, empaquetado derecho y rampas/cancelación.
- Gestos, ausencia de mensaje, referencia larga, parada consumida, fin de cinco
  segundos con SET aún presionado, errores y 100000 transiciones deterministas.
- Buffer con guardas, capacidad de 80000 muestras, límites y frames inválidos,
  selección RX0 independiente de TX2, RMS acumulado y saturación.
- Todos los valores PCM16 atenuados/empaquetados; rampas desde mensajes de una
  muestra hasta cinco segundos. No se modifica el helper PCM validado.

No se simularon el ES8389, DMA, I²C ni fallos físicos de alimentación; estos checks
no sustituyen el ensayo de la placa. La no regresión física se debe comprobar
primero con MODE largo según `README.md`.

Binario: `C:\Kid_Voices\firmware\build\kid_voices_voice_recording.bin`.
Tamaño: 385616 bytes (`0x5E250`), 63% de la partición de aplicación libre.
SHA256: `29bebc0461f96417e1b6f17f1259562ab7fea269ade74e697e60c47bab3089fd`.
ELF SHA256: `f36b83aec5524b08fb41e6f714d91d56ddbda22c143eac4a51928f52f06e8b23`.
Log final: `build/log/idf_py_stdout_output_30952`.
`esptool image-info` confirma ESP32-S31, versión 1.0.0 y checksum/hash válidos.
Los comandos de carga y el procedimiento físico están en `README.md`.

## Fuentes consultadas

- [Guía oficial ESP32-S31-Korvo-1 V1.1](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32s31/esp32-s31-korvo-1/user_guide.html): micrófonos analógicos, TDM y memoria instalada.
- [Esquema oficial V1.1](https://dl.espressif.com/schematics/esp32-s31-korvo-1-schematics.pdf), hoja 4: U6/U7, conexiones y alimentación.
- [ES8389 rev1.0](https://atta.szlcsc.com/upload/public/pdf/source/20250902/D83DF6C36B2B03B18C523F480A71BD56.pdf), figuras 2a/2e, ADC 20/23/2A, PGA 72/73 y F0. Se renderizaron y revisaron las páginas relevantes.
- [ESP-IDF, I²S para ESP32-S31](https://docs.espressif.com/projects/esp-idf/en/latest/esp32s31/api-reference/peripherals/i2s.html): TDM, duplex y DMA; firmas contrastadas con el SDK local 6.2.
- BSP instalado: `managed_components/espressif__esp32_s31_korvo_1/src/bsp_audio.c` y cabecera BSP.
- Driver instalado: `managed_components/espressif__esp_codec_dev/device/es8389/es8389.c`, `es8389_reg.h`, `esp_codec_dev.c` y `platform/audio_codec_data_i2s.c`: ganancia real, secuencia y reconfiguración TDM.
