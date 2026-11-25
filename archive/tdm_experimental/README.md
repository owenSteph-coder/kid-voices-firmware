> ARCHIVO HISTÓRICO INACTIVO. No ejecutar sus comandos de flash en la placa actual: puede usar otra tabla de particiones. El firmware principal se compila desde la raíz del repositorio.

# KID VOICES - TDM EXPERIMENTAL V1

Build verificado: esp32s31,ESP-IDF6.2,sin errores,app310992bytes,version1.0.0.
ELF SHA256: 810b633a7895478fb96442c9997b3f91fda3c151760d4e45573f603395725598
BIN SHA256: c08969cb9774c3355db7e5142548efe458b6e3c3be233f4d503130eb26e0fa21
Los hashes identifican este build; recompilar puede cambiarlos. esptool image-info
verifico checksum e imagenESP32-S31; el identificador esta incluido en elbinario.
No se ejecuto flash. FuentesSTD,sdkconfig,lock y driverES8389 conservaron sus hashes.

Proyecto independiente: C:/Kid_Voices/diagnostics/audio_reference.
Fuente: main/reference_main.c. Binario: build/kv_audio_reference.bin.
Nombre de proyecto kv_audio_reference,version1.0.0,targetesp32s31,ESP-IDF6.2.
Esta version sustituye la referencia antigua automatica a volumen20.
La version anterior fue copiada a backups/audio_reference_before_tdm_v1.
El firmware STD en C:/Kid_Voices/firmware NO se modifica.

## Configuracion y alcance

ESP32 I2S0,simplexTX,master,TDM Philips4x16,total4,mask0xF,WSwidth32,
WSnormal,bit_shift=true,MSBfirst,left_align=true,16kHz,BCLK1.024MHz esperado.
MCLKexternoNC;clk interno de IDF normalmente4.096MHz.
ES8389 esclavo,DAC,PCM16,formatoPhilipsnormal,slot selector0,clock desdeBCLK.
El driver instalado set_fs selecciona ES_I2S_NORMAL. Se conserva: TDM I2S de
trama larga no equivale a DSP-A de pulso corto. Referencia temporal:
datasheetES8389 rev1.0 figuras2a/2e y registros40/49; esta configuracion deriva
del adaptador oficial1.5.11 set_drv_fs ramaTDM,que fijaWS=bits*canales/2.
No se inventa un bitTDM ni se modifica el muxTDMIN,reservados o analogia.
No se afirma resuelta la discrepancia de la guia de placa ni validado el silicio.

Payload [0,0,s,0]: primera palabra de ventanaWSalta lleva tono derecho
segun la interpretacion Philips/slotselector0. Otros slotscero. Es una hipotesis
de correspondencia que se debe confirmar en el bus y salida fisica, no una
prueba de que la ranura del hardware sea correcta solo por compilar.
440Hz,pico2048,volumen44,1smaximo,rampas5ms. No aumenta ningun nivel.

No se llama bsp_audio_init ni al inicializador speaker del BSP para evitar
crear canalesSTD. Se crea el codec con la misma configuracion ES8389 delBSP.
Se incorporo dependenciaBSP1.1.0 solo para el modulo de botones ADC y sus
cabeceras; copiar el modulo kv_buttons preserva la correspondencia fisica.
Ni botones ni linkarBSP ejecutan el inicializador de audioSTD.
Codec_dev1.5.11 y BSP se consumen mediante override_path de sus fuentes
instaladas en firmware/managed_components,sin editarlas.

## Propiedad y verificaciones

Codec abierto una vez, no se reabre entre tonos. Despues de open se consulta
el modo real con i2s_channel_get_info: solo se aceptaTDM y formato4x16/WS32.
Open adapta el modo que ya existe, no creaSTD; el ES8389 config_fmt no llama
al controladorI2S delESP32. Se repite comprobacion antes y despues de cada tono.
Se leen registros02/05/06/40/44/45/46/47/49/61/69/F0/F1/F4.
Se exigen clocks64fs,40=60,mezcla normal,45sin inversion/escalaesperada,
46=47=8E,slotselector0,referenciaanalogica funcional y sin loopbackADC.
69es diagnostico: no se fuerzaSPD_DOWN2 ni se interpreta como derecho.
GPIOPAse lee realmente con input sensing habilitado y debe ser1.
Informacion de clocks es del driver; no medicion fisica del osciloscopio.
Escritura directa i2s_channel_write comprueba retorno y numero de bytes.
Resumen informa bytes deldriver, no telemetria del cable ni potencia audible.
Errores deshabilitan audio hasta reset e intentan cerrar viaAPIcodec.

## Controles

No hay tono automatico. MODE PRESSED en reposo reproduce un tono fijo.
MODE ocupado se ignora; mantener no repite. VOL+/- solo registran eventos.
SET aborta incluso en reposo y bloquea hasta reiniciar. Tarea de audio aplica
fade5ms al siguiente bloque20ms y drenaDMA. Corte audible NO instantaneo:
quedan muestras ya enviadas, hasta90ms nominales mas latencias de tareas.
No se fuerzaPA/mute para detener. Tras error,reset necesario.

## Compilar y cargar EXACTAMENTE esta variante

En terminal activada con C:/Espressif/esp-idf-s31:

    idf.py -C C:\Kid_Voices\diagnostics\audio_reference -B build build

Carga manual,NO ejecutada por el agente:

    idf.py -C C:\Kid_Voices\diagnostics\audio_reference -B build -p COM6 flash monitor

Esto usa bootloader,tabla y app del build de esta referencia,NO hello_world.bin.
Para cargar solo la aplicacion sobre la tabla compatible ya existente:

    idf.py -C C:\Kid_Voices\diagnostics\audio_reference -B build -p COM6 app-flash monitor

Preferir flash completo para no depender de una tabla previamente instalada.
Tras arranque deben aparecer:

    Project name: kv_audio_reference
    KID VOICES - TDM EXPERIMENTAL V1
    AFTER_CODEC_OPEN ACTUAL_I2S_MODE=TDM ... slots=4 data=16 slot_bits=16 WSwidth=32 mask=0xf
    ... ES8389 reg=46 read=8e
    ... ES8389 reg=47 read=8e
    TDM V1 READY: MODE one tone, SET latched abort, VOL+/- log only; no automatic playback

Si aparece hello_world/Codec attenuation test v3/BSP STD2x32 se cargoSTD.
El mensaje del chip "es8389 in I2S Format" (si se habilita DEBUG) es esperado:
describe Philips en el ES8389,no el modo STD/TDM del controlador ESP32.
La evidencia para este ultimo es ACTUAL_I2S_MODE=TDM despues de codec_open.
GuardarELFSHA256 de arranque y toda inicializacion + unMODE +SET.

## Comparacion y retorno a STD

Usar misma alimentacion,J15,parlante y posicion; alejar del oido.
Apagar completamente entrefirmwares para evitar estados conservados delcodec.
EnSTDv3 usar solo primerMODE trasreiniciar (44/2048); no avanzar a50/56/62.
EnTDM cualquierMODE conserva44/2048. Registros46/47 deben ser8Eenambos.
CapturarSCLK,WS,DSDIN; si es posible ROUTdiferencial, no solo comparar audicion.
La comparacion cambia tambien payload [s,s,s,s]->[0,0,s,0],I2Sport y duplex/simplex:
una diferencia de sonido NO atribuye exclusivamente el cambio a la etiquetaTDM.
No garantiza potencia segura para4ohmios/2W; detener ante anomalias.
No conectar masa de osciloscopio a un terminalBTL deJ15.

Retorno manual al programa original,sin modificar su codigo:

    idf.py -C C:\Kid_Voices\firmware -B build -p COM6 flash monitor

Fuentes:
- firmware/managed_components/espressif__esp_codec_dev/platform/audio_codec_data_i2s.c:set_drv_fs
- firmware/managed_components/espressif__esp_codec_dev/device/es8389/es8389.c:set_fs/config_sample
- https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32s31/esp32-s31-korvo-1/user_guide.html#es8389-audio-codec-notes
- https://atta.szlcsc.com/upload/public/pdf/source/20250902/D83DF6C36B2B03B18C523F480A71BD56.pdf
