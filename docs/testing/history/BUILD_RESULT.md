> Documento conservado de una etapa del desarrollo. Sus resultados y comandos corresponden a esa etapa; el estado actual se describe en el README principal. Se anonimizaron datos del entorno.

# AUDIO SOLUTION V1: validación de entrega

Proyecto: `C:\Kid_Voices\firmware`.
ESP-IDF: `C:\Espressif\esp-idf-s31`, cabecera de versión 6.2.0,
revisión del SDK incorporada en la imagen `0e6b480f`.
Target: `esp32s31`.

## Compilación

La compilación final terminó correctamente: imagen ESP32-S31 creada y comprobación
de tamaño aprobada, sin errores. Log:
`build/log/idf_py_stdout_output_33200`.

- Proyecto en la imagen: `kid_voices_audio_solution`, versión `1.0.0`.
- Binario: `build/kid_voices_audio_solution.bin`, 379872 bytes (`0x5cbe0`).
- Partición app: `0x100000`; quedan `0xa3420` bytes libres (64%).
- ELF SHA256: `04c3a3996077f14aee4af581fa146c29b63a1167e90dd4df1ad0ba048d97550a`.
- Binario SHA256: `506e911ffa3ee16ca5066504192a7368f85e43cf211c88e24fd0c4e8f9aa3cf2`.
- `esptool image-info`: chip ESP32-S31, checksum y hash de validación correctos.
- Se verificó que la imagen contiene `KID VOICES - AUDIO SOLUTION V1` y
  `ACTUAL_I2S=TDM_PHILIPS_LONG`.

## Pruebas sin placa

`tests/run_native.ps1` compiló con `-Wall -Wextra -Werror -pedantic` y terminó
con código 0:

```text
PASS: embedded voice, all truncations, RIFF padding, rejected formats, right slot, fade and cancellation bounds
```

Las pruebas comprueban la voz incorporada, todos los truncamientos de ese WAV,
chunks RIFF con relleno, rechazo de formatos incompatibles, empaquetado en el slot
derecho y límites de las rampas. No simulan I²S, el ES8389 ni la etapa analógica.

## Integridad conservada

Se compararon los SHA256 previos y posteriores de `sdkconfig`, `dependencies.lock`,
`main/kv_buttons.c`, `main/kv_buttons.h` y el driver ES8389 instalado: idénticos.
El binario de `C:\Kid_Voices\diagnostics\audio_reference` conserva su hash
`c08969cb9774c3355db7e5142548efe458b6e3c3be233f4d503130eb26e0fa21`.
No se modificó esa variante experimental.

Respaldo recuperable anterior a los cambios:
`C:\Kid_Voices\backups\firmware_before_audio_solution_v1`.
Contiene fuentes, configuración, documentos, imagen anterior, bootloader,
tabla de particiones y un inventario SHA256. `RECOVERY.txt` explica la recuperación.

## Validación física posterior y base estable

El 23 de noviembre de 2026 el usuario confirmó que cargó
`KID VOICES - AUDIO SOLUTION V1` y que el audio se escucha correctamente en su
ESP32-S31-Korvo-1 V1.1. La reproducción queda validada físicamente.

El agente no ejecutó flash. Al documentar y respaldar la versión no se recompiló
ni se modificaron fuentes, configuración, dependencias o binarios. Los hashes de
la imagen y ELF indicados arriba se mantienen.

Esta confirmación no incluye medidas instrumentales de potencia, THD ni capturas
de bus. La ficha estable está en `AUDIO_WORKING_V1.md` y el respaldo completo en
`C:\Kid_Voices\backups\audio_working_v1`.
