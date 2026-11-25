> Documento conservado de una etapa del desarrollo. Sus resultados y comandos corresponden a esa etapa; el estado actual se describe en el README principal. Se anonimizaron datos del entorno.

# Kid Voices — nivel de voz grabada V2

Actualización al iniciar Fase 3: el usuario confirmó la validación física de V2,
con grabación, reproducción y volumen adecuados. La copia funcional completa está
en `C:\Kid_Voices\backups\voice_recording_working_v2`, con integridad verificada.
El texto siguiente conserva el diagnóstico y los resultados originales de su
implementación; su referencia a validación pendiente es histórica.

## Estado y respaldo

El usuario confirmó que V1 graba y reproduce su propia voz y que los botones
funcionan; el nivel grabado sigue siendo bajo. Se preservó el proyecto completo,
incluidos `managed_components`, `build`, fuentes, configuración y `.vscode`, en
`C:\Kid_Voices\backups\voice_recording_working_v1`. Verificación SHA256: PASS,
12732 archivos, 484671002 bytes inventariados. El verificador y el manifiesto
están dentro del respaldo; el SDK/toolchains externos se identifican sin duplicarlos.
El respaldo anterior `audio_working_v1` permanece intacto.

V2 está implementada y probada sin placa. No se ejecutó flash ni se declara
resuelta físicamente la diferencia de volumen. No se recibió un log RAW real
para medir la atenuación exacta de las grabaciones del usuario.

## Diagnóstico basado en código

| Revisión | Hallazgo |
|---|---|
| PGA | API 24 → tabla del driver → 24,5 dB, 72/73=1A con selector diferencial. Se conserva. |
| Ganancias digitales ADC | Se verifican 26/27/28=BF; el driver/datasheet asignan 0 dB, sin atenuación añadida. |
| Filtro de entrada | Driver `es8389_set_bias_on()` aplica 24=6A, 25=0A. Los bits 6/5 de 24 controlan actualización del offset HPF; no son bits de bypass. Se añaden lecturas, sin reconfigurarlos. |
| Ruta | MIC1/U6 → ADC1 → primera palabra de WS bajo, RX0; validada funcionalmente en V1. Se conserva y se registran los cuatro slots. |
| PCM | RX/TX son 16 bits, cuatro slots, 16 kHz. `kv_record_append()` copia un `int16_t` de RX0 sin desplazamientos ni divisiones. No se encontró un desplazamiento software que reduzca la amplitud. |
| Reproducción V1 | `kv_record_play_sample()` solo atenúa si el pico RAW supera 16384; todas las voces débiles pasan a ganancia unidad. |
| Referencia | El WAV incorporado sí está normalizado: pico 16384, RMS completo 1762,65, −25,39 dBFS, DC≈0,001. Incluye pausas. |
| Habilitar RX | Una sola instancia, un par duplex, clocks/slots iguales y apertura única. La captura y reproducción V1 funcionaron físicamente. V2 no cambia esa inicialización. |

La diferencia de escalamiento entre WAV preparado y voz sin nivelado es una causa
software demostrable. Su contribución exacta y el SNR de la captura requieren los
nuevos logs. DC residual, distancia, nivel acústico, ruido o picos transitorios
pueden limitar el nivel útil; no se asumen demostrados. No hay evidencia para
cambiar slots, bits, ganancia analógica o el amplificador. La lectura de registros
no sustituye una captura de bus si aparecieran indicios de un fallo físico de alineación.

## Procesamiento elegido

`main/kv_voice_process.c` analiza el mensaje completo y lo procesa en el mismo
buffer, una sola vez tras terminar la captura, antes de publicar MESSAGE_READY.
No añade un estado ni modifica el módulo de estados. El motor sigue ocupado
durante el procesamiento. No se hace DSP en callbacks ni durante lectura DMA.

1. Medir muestras, pico, RMS, media/DC, RMS AC y saturación RAW. Sumas enteras
   de 64 bits y cálculo en doble precisión; −32768 se trata sin desbordamiento.
2. Calcular DC global. Analizar las muestras centradas sin almacenarlas primero
   como `int16_t`: tras restar DC pueden superar temporalmente ±32768.
3. Analizar energía en ventanas de 320 muestras (20 ms). Estimar p20 de RMS como
   referencia de fondo. Las ventanas con RMS ≥max(128, 2×p20), durante al menos
   60 ms, sirven para estimar RMS de actividad sin que las pausas inflen la ganancia.
4. Una comprobación acotada de autocorrelación en la ventana más fuerte permite
   tratar vocales/tonos sostenidos cuando no hay contraste de energía suficiente.
   Busca un máximo interior de correlación >0,75 en retardos 32–240. No es un VAD
   de voz ni un clasificador de ruido: puede aceptar un zumbido periódico.
5. Objetivo RMS de actividad: **4096 (−18,06 dBFS)**. Límite de pico global:
   **16384 (−6,02 dBFS)**. El RMS aproxima mejor el nivel medio; el pico evita
   saturación. El objetivo admite unos 12 dB de factor de cresta antes de limitar.
6. Aplicar una sola ganancia uniforme y redondear a PCM16. No hay compresión,
   recorte intencional ni cambios de ganancia dentro del mensaje. Se preservan
   muestras, duración, consonantes y pausas. Medir nuevamente el resultado.

Para contenido con actividad, la ganancia final es el mínimo entre
`4096/RMS_actividad`, `16384/pico_centrado` y el tope aplicable. El máximo absoluto
es **16× (+24,08 dB)**. El modo de energía reduce ese tope con
`max(2, 512/max(p20,1))`; 512 es un presupuesto orientativo de fondo, no una
garantía de ruido de salida porque p20 puede contener voz. El modo periódico
conserva el máximo 16× al no disponer de un estimador de fondo independiente.

Sin actividad suficiente ni periodicidad, el contenido estacionario queda
limitado a **2× (+6,02 dB)**. Si el RMS AC global es menor que 64 (−54,19 dBFS)
y tampoco hay actividad suficiente, se detecta silencio/casi silencio y se
guardan ceros manteniendo la duración. La decisión es por mensaje; no se corta
cada pausa con una puerta que pueda fragmentar sílabas.

Los límites pueden impedir alcanzar RMS 4096: se priorizan pico y ganancia
limitados. Un pico aislado grande puede limitar todo el mensaje. No se elimina
el ruido ni se recupera saturación ya producida por el ADC. La estimación de
actividad es heurística; los logs permiten detectar mensajes débiles clasificados
como fondo o una fuente periódica confundida con voz. Estos umbrales se deben
evaluar físicamente antes de modificarlos.

El PGA sigue en 24,5 dB: aumentar la captura sin conocer pico/saturación RAW
podría empeorar distorsión. V2 no modifica registros analógicos, ganancia digital
ADC, PA, volumen de salida, DSP interno del ES8389 ni TDM.

## Reutilización de la reproducción

`playback()` toma directamente el mensaje PCM ya procesado. **No** vuelve a
invocar el atenuador V1 con el pico RAW: hacerlo atenuaría dos veces los mensajes
originalmente altos. Conserva la comprobación estricta de pico, packing derecho,
rampas 20 ms, escritura exacta, drenaje, mute y niveles manuales 60–86.
La voz de referencia y el tono diagnóstico permanecen a su nivel anterior.
Repetir MODE reproduce el mismo buffer, sin acumular normalización.

El buffer sigue limitado a 160000 bytes. El procesador no asigna otra copia:
usa un array de 250 floats (1000 bytes) en la pila y ordenación acotada sin
asignaciones, más variables y un informe estático pequeño. No se habilita PSRAM
ni se cambia `sdkconfig`. Se mantiene la pila existente de 6144 bytes.

## Monitor serial

- `REF_WAV`: medidas reales del asset de referencia, sin aplicar DSP; PGA n/a.
- `REC_DONE` y `RX slot`: diagnóstico RAW de captura ya existente.
- `REC_RAW`: muestras, duración, pico, RMS, RMS_dBFS, AC_RMS, DC, PGA=24,5 dB,
  ganancia digital 1×, factor 1× y muestras cerca de los raíles (magnitud ≥32760).
- `REC_PROCESSED`: las mismas magnitudes después del DSP y ganancia aplicada.
- `NORMALIZE`: modo, objetivo, factor solicitado por RMS, límite por pico, tope
  efectivo, factor aplicado, fondo estimado, actividad y clamps de seguridad.
- `REC_COMPARE`: diferencia del RMS completo frente al WAV. No equivale a una
  comparación perceptual calibrada porque ambos mensajes pueden tener pausas distintas.

`digital_gain` y `normalization_factor` describen **la misma operación**, no dos
ganancias que se multiplican. `gain_dB` es 20log10 del factor. Para audio cero
se utiliza −120 como valor de presentación del log, no como medición exacta.
El resultado debe tener pico ≤16384, saturación PCM16=0 y `safety_clamps=0`.
Un RAW saturado se advierte explícitamente; bajar el pico final no repara ese daño.

## Pruebas nativas

`tests/run_native.ps1`, con C11 y `-Wall -Wextra -Werror -pedantic`, pasa las suites
anteriores de WAV, estados, límite de cinco segundos y empaquetado, además de:

- Voz débil/fuerte, vocal sostenida, objetivo RMS y límite por pico transitorio.
- Silencio, DC puro, ruido bajo, fondo estacionario y voz con ruido.
- Entrada saturada/asimétrica, sumas que exceden int32, todo el alfabeto PCM16.
- Tope 16×, tope 2× del fondo, ausencia de boost de silencio y DC residual ≤0,51.
- Duraciones entre una y 80000 muestras, guardas y argumentos inválidos.
- Dos reproducciones del mismo mensaje, rampas y slot derecho.
- Treinta mensajes aleatorios de longitud máxima, sin desbordamiento ni clipping nuevo.

Resultados numéricos de señales sintéticas, **no grabaciones de la placa**:

| Caso | RAW RMS | RMS procesado | Ganancia | Pico procesado |
|---|---|---|---|---|
| Voz débil con pausas | 400,02 | 2896,31 | 7,240× | 5792 |
| Fondo estacionario | 231,44 | 462,84 | 2× | ≤16384 |
| WAV de referencia, sin modificar | 1762,65 | Sin procesamiento | 1× | 16384 |

No se han probado acústica, alimentación, potencia o distorsión del hardware con
V2. Las pruebas físicas y comandos están en `README.md`. Comparar primero MODE
largo y la grabación al mismo volumen. Guardar REC_RAW, REC_PROCESSED y NORMALIZE;
comprobar luego silencio, límite de cinco segundos, parada SET y reproducción repetida.

## Compilación final

ESP-IDF 6.2, target esp32s31: correcta, sin errores de compilación. Se mantienen
los avisos de deprecación Kconfig del SDK, sin actualizar dependencias.
Log final: `build/log/idf_py_stdout_output_38256`.

- Binario: `C:\Kid_Voices\firmware\build\kid_voices_voice_recording_v2.bin`.
- Imagen ESP32-S31 válida, versión 2.0.0, 390368 bytes (`0x5F4E0`).
- 63% de la partición de aplicación libre.
- BIN SHA256: `b8e28622374e3be0b534ebc959d29a86684324068e15d217ed65573513d43898`.
- ELF SHA256: `950f7acf8d3f9131935d0398a3290b39b5ff676ac114b0eb5b30b67f824ac4cf`.
- DIRAM estática: 67744 bytes; incremento de 200 bytes respecto a V1.
- Memoria restante según enlace: 436000 bytes, antes de asignaciones dinámicas;
  no equivale al heap medido durante ejecución. Mensaje y DMA conservan sus tamaños.

El binario contiene los identificadores V2, REC_RAW, REC_PROCESSED, NORMALIZE y
REF_WAV. El informe estructurado está en `VOICE_RECORDING_V2_VALIDATION.json`.
No se ejecutó flash. Los comandos de carga están en el README.

## Fuentes y archivos

- Driver instalado: `managed_components/espressif__esp_codec_dev/device/es8389/es8389.c`,
  `es8389_float_db_to_mic_gain_enum`, `es8389_apply_mic_pga_gain`, `es8389_set_bias_on`,
  `es8389_config_sample`; adaptador `platform/audio_codec_data_i2s.c`.
- [ES8389 rev1.0](https://atta.szlcsc.com/upload/public/pdf/source/20250902/D83DF6C36B2B03B18C523F480A71BD56.pdf): formato ADC, HPF, ganancias 26–28 y PGA 72/73.
- [FFmpeg, conceptos de normalización](https://ffmpeg.org/ffmpeg-filters.html#dynaudnorm):
  RMS frente a pico, tope de ganancia, umbral para ruido y corrección DC. Se usan
  como referencia conceptual; no se integra FFmpeg ni su normalizador dinámico.

Añadidos: `main/kv_voice_process.c/.h`, `tests/voice_process_test.c`, este documento
y el informe V2. Modificados: `main/kv_audio.c`, identificador en
`main/hello_world_main.c`, ambos CMake, README y ejecutor de pruebas.
Se verificaron hashes idénticos de botones, estados, buffer de captura, helper
PCM, WAV, sdkconfig, manifiesto, lock y driver ES8389 respecto al respaldo V1.
