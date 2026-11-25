# Resultados reales — WIFI CONNECTIVITY V1

Build ESP-IDF6.2/esp32s31 exit0; capacidad2MiB en0x200000, flash16MiB.
Ocho suites nativas PASS;61.466.049 checks LittleFS,734 cortes+6 inicialización;
audio/PCM/TDM/empaquetado/normalización/FSM/red100000ciclos/HTTP/NVS.
Servidor22tests PASS, incluido TCP loopback y caída/reinicio.
Conservación de fuentes protegidas y dependencias PASS.
Placa: DHCP/HTTP registro/heartbeat PASS; servidor stop/restart PASS;
Wi-Fi disconnect/connect PASS; captura/guardado/play+HTTP PASS;
HardReset/autoconexión/catálogo PASS; escucha PASS_USER_CONFIRMED.
Catálogo actual3; mensajes previos intactos. AP outage pendiente por decisión del usuario.

Carga real, arranque, hashes, memoria y pruebas físicas:
[MIGRATION_REPORT.md](../docs/partitioning/MIGRATION_REPORT.md) y
[WIFI_CONNECTIVITY_VALIDATION.json](../docs/connectivity/WIFI_CONNECTIVITY_VALIDATION.json).
Salida nueva: validation_logs/wifi_connectivity_v1_migration_20261124/native_results.txt.
Las pruebas nativas no sustituyen el hardware; revisar pendientes explícitos.
