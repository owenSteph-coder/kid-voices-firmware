> Documento conservado de una etapa del desarrollo. Sus resultados y comandos corresponden a esa etapa; el estado actual se describe en el README principal. Se anonimizaron datos del entorno.

ESTADO: archivo historico de pruebas. El firmware actual es AUDIO SOLUTION V1; ver README.md y AUDIO.md. No usar estos controles antiguos para la version actual.

# KID VOICES - GAIN TEST V4 (STD)

Proyecto principal C:/Kid_Voices/firmware. La referencia TDM queda intacta.
Respaldo previo: C:/Kid_Voices/backups/firmware_before_gain_v4 (SHA256.csv y RECOVERY.txt).
Copia completa de componentes tambien disponible en backups/firmware_v3_20261123_171934.

## Parametros y controles

STD Philips2x32,PCM16 repetido x4,16000Hz: sin cambios.
Tono sinusoidal440Hz,PCM pico fijo8192,maximo1s,rampas20ms (320 muestras).
Al arrancar se fija volumen44 pero NO se reproduce ningun tono.
MODE en reposo aplica y reproduce44 -> 62 -> 74 -> 86,un tono por pulsacion.
Al terminar solo se anuncia el proximo nivel; NO se aplica ni reproduce
hasta otro MODE. MODE ocupado se ignora sin avance. Mantenerlo no repite.
Tras86 queda bloqueado hasta reset,sin vuelta circular ni volumen mayor.
SET bloquea nuevas solicitudes incluso en reposo,hasta reset. Durante el tono,
la tarea hace fade20ms en el siguiente bloque20ms; quedan muestras en DMA
(hasta90ms nominales mas latencias). El corte audible NO es instantaneo.
VOL+/- solo registra eventos. Error o discrepancia deshabilita audio hasta reset.
No hay cambios analogicos,PA,pines,dependencias ni sdkconfig.

## Verificacion previa de compatibilidad

Controlador instalado esp_codec_dev1.5.11 y BSP1.1.0:
_get_vol_db: dB=-50+volumen/2.
BSP hw_gain:20log10(3.3/5)+pa_gain0=-3.609dB.
es8389_set_vol resta hw_gain;vol_calc_reg trunca con escala -95.5+0.5*registro.
PCM8192/32768 implica -12.0412dBFS de pico en todas las etapas.

| API volumen | DAC46/47 esperado | Ganancia DAC dB | Pico equivalente PCM+DAC dBFS |
| --- | --- | --- | --- |
|44|8E|-24.5|-36.54|
|62|A0|-15.5|-27.54|
|74|AC|-9.5|-21.54|
|86|B8|-3.5|-15.54|

Todos los codigos estan dentro del rango00-FF documentado y por debajo deBF
(0dB DAC). No se eleva ningun nivel hasta ganancia DAC positiva. PCM cabe en
int16 y la suma ideal permanece bajo0dBFS; no se requiere modificar el driver.
La escala fina0x45=03 agrega -0.1dB: los niveles estimados tras ese ajuste son
-36.64/-27.64/-21.64/-15.64dBFS. La tabla y log PCM+DAC excluyen esa correccion
y la ganancia analogica,lo indican explicitamente. dBFS de pico NO es RMS,
volumen acustico ni vatios; el PCM del bus siempre permanece -12.04dBFS.

El maximo no es electricamente incompatible segun las especificaciones
consultadas,pero no hay medicion que certifique potencia segura del parlante2W.
Un modelo nominal orientativo (DAC fullscale1.85Vrms,PA2.4x) estima a86/8192
aproximadamente0.74Vrms en salida y0.14W en4ohmios,NO medicion ni garantia.
Supera el anterior umbral de banco propuesto0.5Vrms: no tratar ese umbral como
proteccion automatica (no hay sensor de potencia). Si se conserva ese criterio
de banco,medir y detener manualmente al alcanzarlo,antes de completar la lista.
No continuar ante distorsion,caida de alimentacion o anomalias. Mantener lejos
del oido. Medir audio diferencial filtrado enJ15,no RMS dePWM de claseD ni
conectar masa de osciloscopio a un terminalBTL.

Fuentes locales:
- managed_components/espressif__esp_codec_dev/esp_codec_dev.c:_get_vol_db
- managed_components/espressif__esp_codec_dev/esp_codec_dev_vol.c
- managed_components/espressif__esp_codec_dev/device/es8389/es8389.c:vol_range/set_vol
- managed_components/espressif__esp32_s31_korvo_1/src/bsp_audio.c:hw_gain
Documentacion:
- https://atta.szlcsc.com/upload/public/pdf/source/20250902/D83DF6C36B2B03B18C523F480A71BD56.pdf (DAC volumen y escala)
- https://atta.szlcsc.com/upload/public/pdf/source/20220916/DAE631F3909B9CBB38BDE76E3E6D5896.pdf (NS4150B)

## Diagnosticos

La tarea de audio es la unica que ajusta volumen despues de inicializar,
mediante esp_codec_dev_set_out_vol,nunca escribiendo registros directamente.
Lee AMBOS registros46/47 antes de cada tono y compara con los esperados.
verify_output comprueba nuevamente ganancias antes/despues,formato,ruta yPA.
PA pad debe estar alto y habilitado como salida;LOW ahora es discrepancia fatal.
Los logs V4 muestran volumen,pico,PCM_peak_dBFS,lecturasDAC,ganancias calculadas
desde las lecturas y DAC_equiv_peak_L/R_dBFS (PCM+DAC antes de escala fina/PA).
El resumen de transmisiones y los errores se conservan. rc0 de la API no prueba
actividad fisica ni devuelve numero real de bytesDMA a esta aplicacion.

## Compilar y cargar manualmente

Terminal ESP-IDF6.2 de C:/Espressif/esp-idf-s31:

    cd C:\Kid_Voices\firmware
    idf.py build

Solo si el usuario decide cargar (no ejecutado por el agente):

    idf.py -p COM6 flash monitor

Exigir identificador KID VOICES - GAIN TEST V4,Ready STD2x32 y pico8192.
Primer MODE volumen44;esperar resumen/Next MODE antes de decidir continuar.
Siguientes MODE62,74,86. SET aborta. No hay tono automatico ni barrido.
El resultado fisico sigue pendiente: esta compilacion no demuestra la causa.

