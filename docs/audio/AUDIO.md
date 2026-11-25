> Documento conservado de una etapa del desarrollo. Sus resultados y comandos corresponden a esa etapa; el estado actual se describe en el README principal. Se anonimizaron datos del entorno.

# AUDIO SOLUTION V1: evidencia, implementación y límites

## Estado estable confirmado

El 23 de noviembre de 2026 el usuario confirmó que cargó esta versión en la
ESP32-S31-Korvo-1 V1.1 y que el audio se escucha correctamente. La reproducción
queda validada físicamente y se conserva como base `audio-working-v1`.
El código, la configuración, las dependencias y el binario permanecen intactos.
La ficha de configuración y cambios está en [AUDIO_WORKING_V1.md](AUDIO_WORKING_V1.md).

## Causa principal y alcance

La atenuación acumulada está demostrada en el código: volumen 20 producía
−36,5 dB DAC y PCM 2048 añadía −24,08 dBFS de pico, unos −60,58 dB combinados.
Incluso 44/8192 corresponde a −36,54 dB antes de la escala fina y el PA.
Estas condiciones explican una señal pequeña; no demuestran la única causa física.
Otro programa suena normalmente según el usuario, por lo que se priorizó firmware.
No se recibió una medición física aislada del V4 al nivel 86 durante el diagnóstico.

La solución reconstruye la aplicación de reproducción, no otro barrido aislado:
tono y voz comparten el mismo motor, con volumen manual, cola, tarea y parada.
Se comprueban los bytes del controlador y los registros finales. Se corrige un
mute digital defectuoso sin alterar rutas analógicas. No se atribuye una mejora
a la etiqueta TDM: STD y TDM ya habían sonado bajos. La versión integrada fue
validada físicamente después de su entrega. No se aisló experimentalmente qué
cambio individual fue determinante; la configuración completa constituye la referencia.

## Fuentes oficiales comparadas

- BSP instalado 1.1.0 y BSP master: configuración DAC esclavo, PA activo alto,
  MCLK no conectado y recomendación de 16 kHz. Su fachada inicializa STD.
  https://github.com/espressif/esp-bsp/tree/master/bsp/esp32_s31_korvo_1
- Ejemplo compatible con la placa `display_audio_photo`: usa el BSP y volumen
  inicial 70. Se toma como referencia de uso, sin copiar pantalla ni almacenamiento.
  https://github.com/espressif/esp-bsp/blob/master/examples/display_audio_photo/main/app_disp_fs.c
- Ejemplo local IDF 6.2 `examples/peripherals/i2s/wav_player`: TX simplex,
  relojes antes del códec, apertura y escritura directa I²S con bytes comprobados.
  Admite ES8389/S31 pero usa STD16 y requiere codec_dev ^1.6.0; no certifica
  nuestra combinación exacta de versiones y placa.
- Adaptador instalado 1.5.11, `platform/audio_codec_data_i2s.c:set_drv_fs`:
  rama TDM real, total_slot=channel, left_align=true y WS=bits*canales/2.
- Guía de placa y ES8389 rev1.0: figuras 2a/2e, formato/mute 0x40 y slots 0x49.
  https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32s31/esp32-s31-korvo-1/user_guide.html#es8389-audio-codec-notes
  https://atta.szlcsc.com/upload/public/pdf/source/20250902/D83DF6C36B2B03B18C523F480A71BD56.pdf
- Driver Espressif actual: mute DAC sobre 0x40, propagación de errores y selección
  de reloj desde el bus real. Su interfaz actual ha cambiado: no se reemplaza
  a ciegas bajo el BSP 1.1.0, que depende de ~1.5.
  https://github.com/espressif/esp-audio-dev/blob/main/esp_codec_dev/device/es8389/es8389.c
- Cambios 1.6.0: instancias compartidas y normalización; no demuestran resolver
  nuestra intensidad. Se conserva 1.5.11 y una sola instancia en la aplicación.
  https://components.espressif.com/components/espressif/esp_codec_dev/versions/1.6.1/changelog

Las fuentes descargadas se guardan en `tmp/audio_solution_research`.
No se modificó el controlador instalado. Este contiene escrituras oficiales en
direcciones marcadas reservadas por el datasheet público; la aplicación no añade
ni modifica esas escrituras. Su única escritura explícita de registro es el mute
DAC documentado, conservando los demás bits de 0x40.

## Arquitectura

`kv_audio` posee TX I²S0 y el códec. Usa `bsp_i2c_init` y macros oficiales para
los pines. No llama `bsp_audio_init`/`speaker_init`, evitando crear otro bus STD.
Configura TDM Philips de trama larga, cuatro slots de 16 bits, 16 kHz, WS de
32 ciclos y BCLK de 1,024 MHz (64fs). MCLK externo permanece NC.

El ES8389 conserva PCM16/Philips normal (0x40=60 sin mute), selector de slot 0
y reloj derivado de BCLK, coherente con la fila 64fs del controlador sin MCLK.
El payload es [0,0,right,0]: primera palabra de la ventana WS alta según figura
2e. La reproducción de esta configuración fue validada físicamente por el usuario;
no se aportó una captura instrumental del bus. No se inventa DSP-A, ni se
cambia TDMIN, loopback, mezcla o SPD_DOWN2 mediante ensayo.

Se habilita I²S antes del códec, se selecciona volumen 60, se abre una vez,
se activa mute DAC, se verifican registros/modo y se envía silencio. Después se
crean la cola y tarea. Los relojes continúan activos entre solicitudes; autoclear
envía ceros. No hay aperturas/cierres ni reconfiguraciones por tono.

La tarea aplica el volumen capturado, lee 0x46/47, verifica formato/reloj/ruta,
quita mute, escribe bloques de 5 ms, aplica rampas de 20 ms, drena 50 ms de ceros,
espera 40 ms, activa mute y verifica el estado final. DMA: 3×160 frames (~30 ms).
SET solo fija una bandera; no realiza I²C en callbacks. El corte no es instantáneo.
Se conserva el bloqueo hasta reiniciar. Los errores deshabilitan audio y solicitan
mute/cierre por las APIs del códec; los botones permanecen atendidos.

## Defectos concretos evitados

- `es8389_set_mute` de 1.5.11 actúa sobre ADC 0x20. La aplicación usa únicamente
  DAC 0x40 bits 1:0 mediante read-modify-write y lectura de confirmación.
  Justificación: datasheet p26 y mute DAC corregido de Espressif upstream.
- El setter público de volumen y `open` ocultan algunos errores internos:
  se comprueban ambos registros de volumen y el modo real después de abrir,
  y antes/después de reproducir.
- `esp_codec_dev_write` no devuelve bytes y puede retornar OK al reconfigurar:
  se usa `i2s_channel_write` directamente, como el ejemplo WAV oficial,
  comprobando retorno y longitud exacta, sin reconfiguración concurrente.

## Niveles

Pico máximo PCM: 16384 (−6,0206 dBFS). No se suman canales ni se añade un booster.
La voz se filtra antes de reducir 48 a 16 kHz, se retira DC y se normaliza al límite.
El parser recorre RIFF por chunks: no transmite la cabecera WAV como muestras.

| API manual | DAC46/47 | Ganancia DAC | Pico máximo tras DAC y escala03 |
|---|---|---|---|
|60|9E|−16,5 dB|−22,62 dBFS|
|64|A2|−14,5 dB|−20,62 dBFS|
|68|A6|−12,5 dB|−18,62 dBFS|
|72|AA|−10,5 dB|−16,62 dBFS|
|76|AE|−8,5 dB|−14,62 dBFS|
|80|B2|−6,5 dB|−12,62 dBFS|
|84|B6|−4,5 dB|−10,62 dBFS|
|86|B8|−3,5 dB|−9,62 dBFS|

Curva API: −50+0,5×volumen. Compensación BSP: 20log10(3,3/5)=−3,609 dB.
El driver la resta, trunca el registro y aplica DAC=−95,5+0,5×registro.
La escala fina03 añade −0,1 dB. No sumar dos veces la compensación.
`pa_gain=0` del BSP se conserva; no es una calibración del amplificador real.

## Ruta física y límites eléctricos

El esquema documentado traza ROUTP/N de U5 → C28/C29 → C40/C41 → R88/R89 de
100 kΩ → U8 NS4150B derecho → J15. CTRL de U8 es pin1; VCC pin6/GND pin7,
alimentados desde VCC_5V por R90. La fórmula del fabricante da ganancia nominal
240k/Rin=2,4 V/V. CTRL solo habilita/apaga; no hay otra orden I²C de ganancia.

https://dl.espressif.com/schematics/esp32-s31-korvo-1-schematics.pdf
https://atta.szlcsc.com/upload/public/pdf/source/20220916/DAE631F3909B9CBB38BDE76E3E6D5896.pdf

Modelo orientativo al nivel 86: 1,85 Vrms×0,5×10^(−3,6/20) ≈0,611 Vrms DAC;
con PA2,4x, ≈1,47 Vrms y ≈0,54 W sobre 4 Ω nominales. Al nivel60, ≈0,027 W.
No es una medición ni garantía: el datasheet usa otras condiciones (48 kHz,
MCLK256fs), la impedancia es nominal y alimentación/ganancia reales no se miden.
Se evita clipping numérico; no se certifica potencia segura ni ausencia de
distorsión analógica. Mantener el parlante alejado del oído y detener ante anomalías.

## Observaciones verificables y límites

El código exige modo TDM y formato/reloj coherentes; DAC40=63 idle/60 play,
44 normal, 45 escala03, 46/47 según tabla, 49 slot0, 61 ANA/IBIAS/VREF activos,
F0 sin loopback ADC y PA como salida con nivel lógico alto. Lee 69, F1 y F4.
No equipara SEL2 con ROUT ni fuerza bits. El pad alto no mide VCC ni CTRL en U8.

DONE informa bytes del controlador, pico/RMS y ganancia calculada; por sí solo no
prueba señal en el cable ni sonido. La confirmación de reproducción correcta
proviene de la prueba física del usuario. Si una modificación futura reintroduce
la pérdida de volumen, una medición útil es la componente diferencial de 440 Hz
en ROUTP/ROUTN durante MODE:
una señal normal allí localiza la pérdida después del códec; una señal muy baja
con PCM correcto centra la investigación en reloj/estado/ruta del ES8389.
No conectar masa de osciloscopio a un terminal BTL de J15.

## Validación y recuperación

`tests/audio_pcm_test.c`: asset real, todos los truncamientos, formatos rechazados,
chunks con padding, slot derecho, envolvente y cancelación. Compila con
-Wall -Wextra -Werror y se ejecuta en el host; no es una prueba física del códec.
`main/assets/README.md` conserva procedencia, hashes y preparación de la voz.
La compilación ESP32-S31 valida los tipos y APIs instalados. Posteriormente el
usuario confirmó la reproducción correcta de AUDIO SOLUTION V1 en la placa.

Base estable completa: `backups/audio_working_v1`, incluyendo fuentes,
configuración, dependencias instaladas y todos los artefactos de `build`.
Su manifiesto SHA256 y `Verify-Backup.ps1` permiten comprobar la integridad.

Respaldo V4: `backups/firmware_before_audio_solution_v1`, con hashes verificados.
Componentes completos adicionales: `backups/firmware_v3_20261123_171934`.
Al restaurar en otra ruta, usar un build nuevo por las rutas absolutas de CMake.
El agente no ejecutó flash; la carga y validación las realizó el usuario.
Los ensayos antiguos y la referencia experimental se conservan.
