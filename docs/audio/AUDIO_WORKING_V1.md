> Documento conservado de una etapa del desarrollo. Sus resultados y comandos corresponden a esa etapa; el estado actual se describe en el README principal. Se anonimizaron datos del entorno.

# Kid Voices: base estable audio-working-v1

## Validación y alcance

Fecha de confirmación: **23 de noviembre de 2026**, zona America/Bogota.
El usuario confirmó que `KID VOICES - AUDIO SOLUTION V1` fue cargado en la
ESP32-S31-Korvo-1 V1.1 y que el audio se escucha correctamente.
La reproducción queda validada físicamente y esta versión es la base estable.

La confirmación es de reproducción audible correcta. No se proporcionaron medidas
de potencia o distorsión ni resultados desglosados de cada botón, nivel y muestra.
Los controles siguientes describen el código conservado, sin ampliar el alcance
de la confirmación recibida. La captura por micrófonos y la comunicación siguen pendientes.

Al crear este respaldo solo se actualizó documentación. No se cambiaron fuentes
C/H, CMake, `sdkconfig`, dependencias, configuración de VS Code ni binarios.
No se compiló ni se ejecutó flash.

## Identidad y entorno

| Elemento | Versión o configuración conservada |
|---|---|
| Proyecto activo | `C:\Kid_Voices\firmware` |
| Nombre de proyecto / aplicación | `kid_voices_audio_solution` / `1.0.0` |
| Identificador de arranque | `KID VOICES - AUDIO SOLUTION V1` |
| Placa / salida | ESP32-S31-Korvo-1 V1.1 / J15, canal derecho |
| Altavoz | 4 Ω, 2 W |
| Códec / amplificador | ES8389 / NS4150B |
| ESP-IDF / target | 6.2.0 / `esp32s31` |
| SDK | `C:\Espressif\esp-idf-s31`, commit `0e6b480f858c69862ffb6001d96e9eef74599a6e` |
| BSP | `espressif/esp32_s31_korvo_1` 1.1.0 |
| Códec / botones | `espressif/esp_codec_dev` 1.5.11 / `espressif/button` 4.2.3 |
| Puerto conservado | COM6 |

Todas las versiones transitivas se conservan en `dependencies.lock` y con sus
archivos instalados en `managed_components`. Mantener esta referencia intacta al
desarrollar la futura captura y comparar los cambios de forma reversible.

## Configuración funcional del audio

`main/kv_audio.c:initialize()` crea un único canal TX I²S0, sin RX. Usa
`bsp_i2c_init()` y las macros de pines del BSP; no llama la fábrica de audio STD
del BSP. El códec se crea con la configuración DAC esclavo y PA activo alto del BSP.
I²S se habilita antes de abrir el dispositivo. `esp_codec_dev_open()` se ejecuta
una vez; el códec permanece abierto y los relojes activos entre reproducciones.

| Parámetro | Valor |
|---|---|
| Transporte | TDM Philips de trama larga |
| Frecuencia de muestreo | 16000 Hz |
| Slots / máscara | 4 / `0x0F` |
| Datos / ancho de slot | 16 / 16 bits |
| WS | 32 ciclos BCLK, polaridad normal |
| BCLK | 64fs = 1024000 Hz nominales |
| Alineación | MSB primero, desplazamiento Philips, alineación izquierda |
| MCLK externo | `BSP_I2S_MCLK`, NC |
| Distribución de muestras | `[0, 0, right, 0]`, `kv_pcm_pack_right()` |
| Bloque de escritura | 80 frames, 5 ms |
| DMA | 3 descriptores × 160 frames, unos 30 ms |
| Pico PCM máximo | 16384, −6,02 dBFS |
| Rampas | Entrada, salida y parada de 320 muestras, 20 ms |

El tono es sinusoidal, 440 Hz, un segundo. La voz incorporada es WAV PCM16 mono
a 16 kHz, 31942 muestras (~1,996 s); se omite la cabecera y se comparte el motor
de reproducción. Procedencia y hashes: `main/assets/README.md`.

La tarea y cola de `kv_audio` separan la reproducción de los callbacks de botones.
`write_exact()` comprueba retorno y número de bytes de `i2s_channel_write()`.
`verify_state()` verifica el modo aplicado después de abrir y durante la operación.

## Volumen, mute y ruta

El arranque selecciona volumen 60. VOL+/VOL− eligen manualmente
60, 64, 68, 72, 76, 80, 84 o 86, en reposo. La selección se aplica mediante
`esp_codec_dev_set_out_vol()` en la siguiente solicitud explícita; no hay barrido.
Los registros esperados 0x46/0x47 son respectivamente
`9E, A2, A6, AA, AE, B2, B6, B8`, con ganancia DAC de −16,5 a −3,5 dB.
La curva y compensación de hardware se explican en `AUDIO.md`.

El controlador 1.5.11 aplica su mute público a ADC 0x20. `dac_mute()` usa
read-modify-write de **solo los bits 1:0 de DAC 0x40**, documentados en el datasheet
y en la implementación posterior de Espressif. Espera 0x63 en reposo y 0x60 al
reproducir; conserva los demás bits. La aplicación no escribe registros analógicos
ni reservados. Los componentes oficiales instalados se preservan sin parches.

Se verifican fuente DAC normal (0x44), escala de salida 0x45, volumen 0x46/47,
selector 0x49 y los bits documentados de alimentación 0x61. Se lee 0x69 sin forzar
SPD_DOWN1/2 ni atribuir SEL2 a un canal por su nombre. El amplificador utiliza
`BSP_POWER_AMP_IO`, activo alto; se comprueba dirección y nivel lógico real.
La ruta documentada es ROUTP/N → U8 NS4150B derecho → J15.

## Controles conservados

- MODE corto: al soltar, tono de un segundo.
- MODE mantenido 1500 ms: voz incorporada; soltar no añade un tono.
- VOL+/VOL−: selección manual del siguiente volumen, solo en reposo.
- SET: parada con rampa y bloqueo de nuevas reproducciones hasta reiniciar.
- Reiniciar: nivel 60 y ninguna reproducción automática.

Se conserva `kv_buttons`, `bsp_iot_button_create()`, el ADC compartido y la
correspondencia física corregida. No se añadieron grabación, Wi-Fi ni almacenamiento.

## Diferencias frente a los ensayos anteriores

| Antes | Base estable AUDIO SOLUTION V1 |
|---|---|
| Barridos separados de tono, amplitud o volumen | Motor común para tono y voz con volumen manual |
| Principal STD de 2×32 y palabras PCM16 repetidas; referencia TDM independiente | Principal TDM Philips 4×16 con muestra solo en la posición derecha |
| Pruebas muy atenuadas, p. ej. volumen 20 / PCM 2048 (~−60,6 dB combinados) | Pico límite 16384 y niveles manuales 60–86, con ganancia y registros comprobados |
| Riesgos de reconfiguración/apertura y estado compartido del adaptador | TX simplex con propietario único y apertura única |
| Mute público del driver 1.5.11 actúa en el ADC | Mute DAC documentado con lectura de confirmación |
| Éxito indicado principalmente por retorno de la transmisión | Bytes exactos, configuración final, registros y reproducción física confirmada |

La mejora está confirmada para la configuración integrada. No se puede atribuir
experimentalmente a un cambio aislado: la referencia TDM anterior también había
sonado baja. Se mantienen los límites y las comprobaciones existentes.

## Binarios e integridad

Binario validado: `build/kid_voices_audio_solution.bin`, 379872 bytes.
SHA256: `506e911ffa3ee16ca5066504192a7368f85e43cf211c88e24fd0c4e8f9aa3cf2`.

ELF SHA256: `04c3a3996077f14aee4af581fa146c29b63a1167e90dd4df1ad0ba048d97550a`.
También se conservan bootloader, tabla de particiones, archivos de carga, mapas,
objetos y logs del directorio `build`. Véase `BUILD_RESULT.md` para la compilación.

Respaldo completo: `C:\Kid_Voices\backups\audio_working_v1`.
Incluye el proyecto completo y una copia de `.vscode` del workspace, un manifiesto
SHA256, verificador y procedimientos de recuperación. El SDK y sus toolchains,
externos al proyecto, se identifican pero no se duplican en el respaldo.

No existe un repositorio Git para este proyecto: no se creó commit, etiqueta ni push.
`audio-working-v1` identifica esta base documental; no representa una etiqueta Git existente.
La variante `C:\Kid_Voices\diagnostics\audio_reference` permanece independiente e intacta.
