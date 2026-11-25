# Historial de desarrollo

## Importación del repositorio — 2026-11-24

- Importado OpenWA MVP — DEMO READY FIX como versión principal, sin cambiar los
  fuentes activos C/H, CMake, manifiesto, lock ni tabla de particiones.
- Documentación histórica organizada y anonimizada; diagnóstico TDM separado.
- Configuración reproducible y herramientas para generar TLS exclusivamente local.
- Integraciones FastAPI/OpenWA incluidas sin sesiones, bases, claves o grabaciones.

## OpenWA MVP — DEMO READY FIX

Selección del último entrante válido, sincronización del estado con el diario,
tratamiento de audio ocupado separado del error de red, limpieza explícita de
demo y reclamación solo de mensajes confirmados/escuchados. Se preserva el audio.

## Etapas anteriores comprobadas

OpenWA MVP: transferencia bidireccional y escucha confirmadas físicamente;
resolución estricta PN/LID. Voice Messaging V1: HTTPS/colas y Cloud API simulada.
Wi-Fi Connectivity V1: Wi-Fi y heartbeat con audio. Message Storage V1: WAV y
LittleFS. Voice Recording V1/V2: captura y normalización. Audio Solution V1:
reproducción validada. Experimentos previos: STD/TDM, atenuación y tono.

La lista de snapshots reales y sus límites está en `docs/history/VERSIONS.md`.
Estos apartados describen etapas comprobadas, no un historial Git preexistente.
