# Pruebas, evidencias y límites

Los informes copiados de etapas anteriores conservan sus resultados originales,
con rutas personales, IP del laboratorio y MAC/ID de la placa anonimizados.
`docs/testing/validation/` contiene también el cierre de la demostración real
OpenWA MVP y la preparación de DEMO READY FIX. Un archivo VALID o un retorno I2S
no se convierten por sí mismos en confirmación de sonido audible.

El último arreglo tenía build y mini-tests aprobados, se cargó y arrancó, y dejó
0/5 mensajes con dos consultas de inbox sin errores. La escucha confirmada de la
demostración completa corresponde al MVP inmediatamente anterior. No se inventa
una repetición de esa validación para el arreglo.

Esta tarea de repositorio realiza una nueva compilación en una copia separada;
no ejecuta flash, no abre COM6 y no borra ni modifica mensajes de la placa.
El resultado de esa verificación figura en `REPOSITORY_VERIFICATION.json`.

Pruebas portables conservadas: PCM, estado/búfer, procesamiento, almacenamiento
LittleFS/posix, red/HTTP/NVS, transferencias, diario, protocolo y controles MODE/SET.
Los scripts `run_*.ps1` usan GCC nativo y fuentes de las dependencias resueltas.
No es necesario ejecutarlas todas para organizar el repositorio.

Los antiguos `verify_*build.py`/`verify_voice_messaging.py` dependían de respaldos,
un servidor y rutas privadas de un computador específico. Se excluyeron como
herramientas no portables; no se presentan como pruebas ejecutables universales.
Los directorios de binarios, resultados temporales y logs crudos no se publican.
