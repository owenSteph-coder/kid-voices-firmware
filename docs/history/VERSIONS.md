# Versiones conservadas y procedencia

No existía un repositorio Git en el proyecto de trabajo. Esta importación no
inventa commits ni fechas de desarrollo anteriores: conserva documentación real
y registra los snapshots que existen en los respaldos locales. Los respaldos
completos, grabaciones, secretos y binarios permanecen fuera de Git y no se modificaron.

| Etapa / banner encontrado | Snapshot local existente | Proyecto |
|---|---|---|
| Diagnóstico de atenuación STD | `firmware_v3_20261123_171934` | `hello_world` |
| Diagnóstico de atenuación STD | `firmware_before_gain_v4` | `hello_world` |
| KID VOICES - GAIN TEST V4 | `firmware_before_audio_solution_v1` | `hello_world` |
| KID VOICES - AUDIO SOLUTION V1 | `audio_working_v1` | `kid_voices_audio_solution VERSION 1.0.0` |
| KID VOICES - VOICE RECORDING V1 | `voice_recording_working_v1` | `kid_voices_voice_recording VERSION 1.0.0` |
| KID VOICES - VOICE RECORDING V2 | `voice_recording_working_v2` | `kid_voices_voice_recording_v2 VERSION 2.0.0` |
| KID VOICES - MESSAGE STORAGE V1 | `message_storage_working_v1` | `kid_voices_message_storage VERSION 1.0.0` |
| KID VOICES - WIFI CONNECTIVITY V1 | `wifi_connectivity_working_v1` | `kid_voices_wifi_connectivity VERSION 1.0.0` |
| KID VOICES - VOICE MESSAGING V1 | `voice_messaging_before_openwa_v1` | `kid_voices_voice_messaging VERSION 1.0.0` |
| KID VOICES - OPENWA MVP | `demo_ready_fix_20261124_165510` | `kid_voices_openwa_mvp VERSION 1.0.0` |
| Diagnóstico previo a TDM | `audio_reference_before_tdm_v1` | `kv_audio_reference` |
| OpenWA MVP — DEMO READY FIX, activo | árbol fuente auditado | `kid_voices_openwa_mvp VERSION 1.0.0` |

Audio Solution V1, Voice Recording V1/V2, Message Storage V1 y Wi-Fi Connectivity
V1 tienen documentos e informes de sus etapas bajo `docs/`. El OpenWA MVP previo
tiene evidencia real de intercambio y escucha. DEMO READY FIX añade selección
de entrantes, limpieza explícita y reclamación de espacio; su estado exacto
está en los informes anonimizados, sin extrapolar pruebas físicas anteriores.

La referencia `archive/tdm_experimental` conserva el código del experimento TDM
y su README histórico. Solo sus rutas de dependencia se ajustaron para apuntar
al cache raíz de componentes; no participa en el build del firmware principal.
El diagnóstico anterior STD y las pruebas de ganancia se conservan como historia
en los documentos de audio; no se añadieron copias completas redundantes del SDK.

Para recuperar un snapshot antiguo completo hay que acudir a los respaldos
locales originales. Este repositorio conserva la versión activa completa y la
historia documental; no pretende contener una copia integral de cada respaldo.
