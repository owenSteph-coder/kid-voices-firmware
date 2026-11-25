> Documento conservado de una etapa del desarrollo. Sus resultados y comandos corresponden a esa etapa; el estado actual se describe en el README principal. Se anonimizaron datos del entorno.

ESTADO: archivo historico de pruebas. El firmware actual es AUDIO SOLUTION V1; ver README.md y AUDIO.md. No usar estos controles antiguos para la version actual.

# Ganancia de reproducciÃ³n: evidencia y propuesta de prueba

Prueba actual v3: PCM fijo2048 y volumen44/50/56/62 mediante MODE, mÃ¡ximo62.
Registros esperados8E/94/9A/A0, verificados en el driver instalado. Ver
VOLUME_TEST.md. Los estados y ensayos descritos debajo son antecedentes.
El usuario informa sonido normal con otro programa sin cÃ³digo disponible;
esto apoya capacidad del hardware, pero no identifica diferencias de configuraciÃ³n.

Estado actual: el usuario confirmÃ³ fÃ­sicamente los siete niveles20â€“44 y sus
registros esperados, pero la salida continÃºa tenue. Ahora VOLUME_TEST.md
describe una prueba diferente: cÃ³dec fijo44 y PCM2048/4096/8192 por MODE.
La prueba20â€“44 de abajo es antecedente, no el comportamiento actual.

ActualizaciÃ³n: la escalera descrita abajo ya estÃ¡ implementada en el firmware
principal; ver VOLUME_TEST.md. PCM fijo 2048, avance manual mediante MODE,
SET aborta hasta reiniciar. Las referencias a "pendiente" y volumen fijo20
describen el estado previo. El diagnÃ³stico fÃ­sico sigue sin demostrarse.

## ConclusiÃ³n y alcance

Estado actual V4: ver VOLUME_TEST.md. STD sin cambios,PCM8192,volumen44/62/74/86,
registros8E/A0/AC/B8,ganancias-24.5/-15.5/-9.5/-3.5dB,rampas20ms.
Los estados y propuestas anteriores de este documento son antecedentes.
No se cambia TDM. El usuario informa sin mejora audible en la prueba TDM;
la nueva prueba STD aumenta solo los niveles solicitados explicitamente.

La explicaciÃ³n mÃ¡s probable del tono muy tenue es la atenuaciÃ³n intencional:
el cÃ³dec estÃ¡ a aproximadamente -36.5 dB y el PCM aÃ±ade entre -24.08 y -12.04 dB.
Esto predice una seÃ±al pequeÃ±a aun con PA habilitado. Es una hipÃ³tesis fÃ­sica
fuerte apoyada por una atenuaciÃ³n digital demostrada, no una mediciÃ³n de salida.
No descarta alimentaciÃ³n, montaje, ruta analÃ³gica o incompatibilidad de formato.
No se modifica el cÃ³digo de reproducciÃ³n, ningÃºn registro, volumen ni formato.
Los botones actuales siguen cambiando solo la amplitud PCM con DAC volumen20.
La tabla de volumen propuesta abajo NO estÃ¡ instalada en esos controles.

Versiones inspeccionadas: BSP esp32_s31_korvo_1 1.1.0, esp_codec_dev 1.5.11,
ESP-IDF 6.2. Fuentes locales bajo firmware/managed_components:

* espressif__esp_codec_dev/device/es8389/es8389.c: vol_range,
  es8389_set_vol, set_bias_on, set_mute, set_fs, enable y open.
* espressif__esp_codec_dev/esp_codec_dev.c: curva de volumen y dispatch hardware.
* espressif__esp_codec_dev/esp_codec_dev_vol.c: cÃ¡lculo y cuantizaciÃ³n.
* espressif__esp32_s31_korvo_1/src/bsp_audio.c: configuraciÃ³n ES8389 y hw_gain.

## Registros de volumen: no son atenuadores invertidos

0x46 controla volumen digital DAC1; 0x47 DAC2. En esta configuraciÃ³n el BSP
escribe la misma ganancia en ambos. Un cÃ³digo mayor significa mayor nivel.
Driver y datasheet coinciden en una escala de 0.5 dB por paso:

    ganancia_dB = -95.5 + 0.5 * cÃ³digo_decimal

| CÃ³digo | Significado |
| --- | --- |
| 0x00 | -95.5 dB |
| 0x76 (118 decimal) | -36.5 dB |
| 0xBF (191 decimal, referencia/default) | 0 dB |
| 0xFF | +32 dB; no se propone usarlo |

El datasheet llama a estos campos DAC_SW_VOLUME: son controles digitales
internos del cÃ³dec, distintos de una multiplicaciÃ³n software del buffer ESP32.

## TraducciÃ³n de esp_codec_dev_set_out_vol(20)

1. La curva predeterminada es -50 dB a volumen0 y 0 dB a volumen100, con caso
   especial volumen0=-96 dB. Volumen20 -> -40 dB, no 20% de tensiÃ³n.
2. El BSP declara pa_voltage=5.0, codec_dac_voltage=3.3 y pa_gain omitido (=0).
   esp_codec_dev_col_calc_hw_gain devuelve 20log10(3.3/5)=-3.609 dB.
3. es8389_set_vol resta hw_gain: -40-(-3.609)=-36.391 dB.
4. La conversiÃ³n del driver trunca el registro a 118=0x76: -36.5 dB reales en
   la escala DAC. Es exactamente el valor que muestran los logs del usuario.

No se suman -40 y -36.5: son etapas de traducciÃ³n del MISMO ajuste.
SÃ­ se suma la atenuaciÃ³n PCM al valor final del DAC:

| Pico PCM | PCM dBFS de pico | DAC dB | Suma antes de otros ajustes/PA |
| --- | --- | --- | --- |
| 2048 | -24.08 | -36.5 | -60.58 |
| 4096 | -18.06 | -36.5 | -54.56 |
| 8192 | -12.04 | -36.5 | -48.54 |

El driver ES8389 proporciona base.set_vol; el cÃ³digo actual no activa volumen
software adicional. Repetir muestras en cuatro posiciones no las divide por
cuatro ni suma ganancia al canal derecho. 0x45=0x03 aporta un ajuste fino de
escala de -0.1 dB; no explica decenas de dB de pÃ©rdida. 0x44 permite mezclas y
selecciÃ³n de fuentes: el valor real debe conservarse en el log; no asumimos
que una ruta dinÃ¡mica sea correcta solo por el retorno de una escritura.

## Ruta derecha y ganancia analÃ³gica

El esquema oficial V1.1, hoja04_Audio, traza ROUTP/N de U5 (pines12/13),
C28/C29, nets ES_ROUTP/N, C40/C41, R88/R89 de100k, U8 NS4150 y J15.
La revisiÃ³n NS4150B del fabricante fija AVD=240k/Rin: con100k, nominalmente
2.4 V/V = +7.60 dB. No es un amplificador cuya ganancia se configure por I2C;
CTRL solo selecciona operaciÃ³n/apagado. No se encontrÃ³ una segunda orden
digital de ganancia necesaria. Se requieren seÃ±al analÃ³gica, alimentaciÃ³n,
desacoplo y ausencia de protecciÃ³n por fallo, ademÃ¡s de CTRL alto.

El BSP no incluye esa ganancia resistiva en pa_gain (valor0). Por ello su
compensaciÃ³n hw_gain no equivale a una calibraciÃ³n de la ruta real. AÃ±adir
pa_gain=7.60 harÃ­a que el driver redujera aÃºn mÃ¡s la ganancia DAC para el mismo
volumen: no serÃ­a una correcciÃ³n justificada para obtener mÃ¡s sonido.

Modelo orientativo, NO mediciÃ³n ni garantÃ­a: usando la salida DAC diferencial
tÃ­pica1.85 Vrms a escala completa del datasheet y PA2.4 V/V, con0x76 se obtiene:

| Pico | DAC ideal mVrms | Salida PA ideal mVrms | VÂ²/4 nominal, microW |
| --- | --- | --- | --- |
| 2048 | 1.73 | 4.15 | 4.31 |
| 4096 | 3.46 | 8.30 | 17.24 |
| 8192 | 6.92 | 16.61 | 68.96 |

Este orden de magnitud explica sonido audible solo muy cerca. No demuestra
que la placa entregue esos valores: la especificaciÃ³n DAC tiene condiciones
de ensayo distintas (48kHz/alimentaciÃ³n), no mide el PA ni la impedancia real.
La pequeÃ±a correcciÃ³n0x45 y pÃ©rdidas de acoplo tampoco se incluyen en el modelo.
Los condensadores de acoplo nominales no sugieren una pÃ©rdida de decenas de dB
a440Hz con Rin100k, pero componentes o soldaduras defectuosos siguen posibles.

## HabilitaciÃ³n, mute, 0x69 y formato

La secuencia oficial crea el ES8389 en modo DAC/esclavo, usa bias_on y habilita
PA_CTRL activo-alto. bias_on libera reset DAC0x4D, configura bias/CSM y modifica
solo bit5 de0x69. Ese bit aparece reservado en el datasheet pÃºblico rev1.0;
no lo reescribimos ni deducimos de Ã©l una habilitaciÃ³n analÃ³gica documentada.
0x69=0xA0 deja HPLSW/HPRSW=0 (lineout), SPD_DOWN1=0 y SPD_DOWN2=1 (SEL2 apagado).
No se documenta inequÃ­vocamente que SEL2 sea ROUT derecho; no se fuerza su bit.
0x61=0xF9 es consistente con referencias/bias habilitados segÃºn los controles
documentados. DAC0x40=0x60 tiene ambas entradas sin mute. El set_out_mute del
driver1.5.11 toca0x20 (ADC), no debe tomarse como prueba de mute DAC correcto.

PA=1 es lectura del pad con entrada habilitada. No mide U8 CTRL ni R_VCC. El
fabricante da CTRL alto mÃ­nimo1.2V y alimentaciÃ³n de operaciÃ³n3.0-5.0V en su
tabla elÃ©ctrica. Verificar ambos en U8 durante el tono, no solo en el ESP32.

El firmware principal sigue usando STD2x32/PCM16 repetido,16kHz. La guÃ­a oficial
indica TDM, pero el BSP1.1.0 inicializa STD y el ES8389 instalado selecciona
ES_I2S_NORMAL. Esta discrepancia continÃºa: oÃ­r440Hz prueba que una parte de la
seÃ±al llega, no valida amplitud/palabras/slots completos. Comparar el bus con la
referencia aislada TDM en diagnostics/audio_reference y medir las muestras.
No cambiar formato y volumen simultÃ¡neamente durante una prueba de ganancia.

## Prueba propuesta: pendiente de implementar, sin barrido automÃ¡tico

Primero medir el estado actual. Si la ruta estÃ¡ alimentada correctamente y las
mediciones permiten avanzar, fijar el PCM en2048 (no combinar con8192), conservar
440Hz/1s/rampas y variar SOLO esp_codec_dev_set_out_vol mediante API oficial:

| Volumen propuesto | Registro esperado0x46/47 | Ganancia DAC | Paso relativo |
| --- | --- | --- | --- |
| 20 | 0x76 | -36.5 dB | inicio |
| 24 | 0x7A | -34.5 dB | +2 dB |
| 28 | 0x7E | -32.5 dB | +2 dB |
| 32 | 0x82 | -30.5 dB | +2 dB |
| 36 | 0x86 | -28.5 dB | +2 dB |
| 40 | 0x8A | -26.5 dB | +2 dB |
| 44 | 0x8E | -24.5 dB | techo inicial, no subir sin nueva evaluaciÃ³n |

Cada paso es una decisiÃ³n manual y una activaciÃ³n separada. Leer0x46/47 despuÃ©s
del ajuste, pues el wrapper no propaga todos los errores I2C. Cada+2dB debe
producir aproximadamente1.259 veces la tensiÃ³n RMS de audio si todo es lineal.
Con PCM2048, volumen44 equivale aproximadamente al nivel digital combinado ya
ensayado con PCM8192/volumen20: no demuestra seguridad elÃ©ctrica, pero limita
este primer estudio sin acercarse al0dB DAC o a su mÃ¡ximo+32dB.

Como lÃ­mite inicial de banco propuesto, detenerse antes de superar0.5Vrms de
audio diferencial filtrado en J15 (VÂ²/4â‰ˆ62.5mW nominal), o antes ante distorsiÃ³n,
caÃ­da de alimentaciÃ³n o comportamiento anormal. No es un lÃ­mite certificado
del parlante:4ohmios es nominal y su impedancia cambia con frecuencia. Si no
puedes medir tensiÃ³n, no tratar este plan como autorizaciÃ³n de potencia segura
ni continuar por encima de los niveles ya caracterizados fÃ­sicamente.

El parlante es4ohmios/2W. El PA puede exceder2W segÃºn carga/alimentaciÃ³n/THD;
PCM/volumen no son vatÃ­metros. Mantenerlo alejado del oÃ­do y conservar SET como
parada del ensayo. No hay cambio automÃ¡tico de nivel ni bucle de tonos.

## Mediciones que discriminan causas

1. U8 pin6 respecto a GND pin7: alimentaciÃ³n real y caÃ­da durante el tono.
   U8 CTRL pin1: nivel alto real. PA del MCU no sustituye estas medidas.
2. Medir ROUTP/N U5 pines12/13 y despuÃ©s U8 IN+/IN- pines3/4 diferencialmente.
   Con0x76 deberÃ­an ser seÃ±ales muy pequeÃ±as; usar sensibilidad apropiada.
3. Medir U8 OUT+/OUT- pines8/5 y J15 con tÃ©cnica diferencial. Extraer la
   componente de audio: RMS de PWM sin filtrar NO es RMS del tono y no sirve
   para calcular potencia de audio. No conectar masa de osciloscopio a un borne
   BTL. Esperar una ganancia cercana a2.4 si la etapa estÃ¡ en rÃ©gimen lineal.
4. Si cada paso API produce+2dB medidos en ROUT y la relaciÃ³n PA es2.4, la
   atenuaciÃ³n configurada explica el resultado. Si la relaciÃ³n se rompe en
   alguna etapa, localizar allÃ­ alimentaciÃ³n, carga, acoplo, protecciÃ³n o ruta.
5. Si las muestras reconstruidas del bus no tienen la amplitud prevista,
   resolver formato/slots antes de compensarlo subiendo volumen.

No se realizaron estas mediciones fÃ­sicas en esta sesiÃ³n. El cÃ³digo, BSP,
sdkconfig y los niveles actuales quedan intactos; se compila el firmware
principal para verificar su estado, sin flash.

Referencias primarias:

* ES8389, fabricante, rev1.0 pp13/28/31, copia pÃºblica:
  https://atta.szlcsc.com/upload/public/pdf/source/20250902/D83DF6C36B2B03B18C523F480A71BD56.pdf
* NS4150B, fabricante, Mar2021 v1.1 pp3/7, copia pÃºblica:
  https://atta.szlcsc.com/upload/public/pdf/source/20220916/DAE631F3909B9CBB38BDE76E3E6D5896.pdf
* Esquema oficial V1.1, hoja04_Audio:
  https://dl.espressif.com/schematics/esp32-s31-korvo-1-schematics.pdf
* GuÃ­a oficial, notas ES8389/TDM:
  https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32s31/esp32-s31-korvo-1/user_guide.html#es8389-audio-codec-notes

