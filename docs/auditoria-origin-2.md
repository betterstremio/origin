# Origin · Segunda auditoría técnica y de uso

13 de diciembre de 2026 · Base `origin/main` en `4f0f87ef` · Versión 3.2.1 · Rama local `modernization/second-audit`

## Decisión de entrega

**Probar primero una compilación candidata de Android y Windows.** La revisión encontró fallos de compatibilidad y empaquetado, presión de memoria evitable y trabajo repetido al instalar y cargar idiomas. Los cambios están implementados en la rama. Falta comprobar los paquetes finales en destino antes de publicar.

Esta segunda pasada complementa `docs/auditoria-origin.md`, que contiene la comparación histórica y las propuestas anteriores. Se revisó el código común y las rutas de compilación y distribución de Android, Windows, macOS, iOS, tvOS, webOS y Tizen, además del escritorio de desarrollo. Las mediciones corresponden a la base indicada y a los cambios de esta rama. Las PR #228–240 seguían pendientes al tomar la base. No se repitieron pruebas binarias de las etiquetas antiguas.

## Cambios realizados

| Prioridad | Hallazgo y efecto | Solución y evidencia |
|---|---|---|
| Alta | Android admite API 24. En el siguiente inicio con una marca de instalación existente se llamaba a [Files.readAllBytes, disponible desde API 26](https://developer.android.com/reference/java/nio/file/Files#readAllBytes(java.nio.file.Path)). | `MainActivity.copyAssetsIfNew` compara bytes UTF-8 con longitud acotada mediante DataInputStream. Una marca ilegible fuerza la copia. Falta probar en API 24 y 25. |
| Alta | `tools/android/build-apk.sh` ocultaba la salida fallida de Gradle y podía imprimir APK_OK tras fallar apksigner. | Se propaga el estado de Gradle y se verifica cada APK antes de copiarlo. Prueba aislada con dobles de ambos comandos que devolvieron 31, 32 y 0. Solo el éxito produjo la copia. |
| Alta | `net_file` permitía consumir más memoria leyendo la caché que descargando el mismo contenido. Varias lecturas aceptaban datos parciales o usaban reservas fallidas. | `src/core/file_read.h` comprueba tamaño, posicionamiento, reserva, lectura completa y cierre. Límites de 32 MiB para respuestas, 8 para TMDB, 16 para fuentes y 2 para colecciones, idiomas, iconos y guías. El límite de colecciones coincide con HTTP. Pruebas de archivo ausente, vacío, binario, exacto, excesivo y recuperación posterior. |
| Alta | Al sustituir un fichero, AniList y el mapa de anime borraban el anterior antes de renombrar. Colecciones ignoraba el fallo de cierre. | Se conserva el destino hasta el reemplazo y se limpia el temporal fallido. Si el mapa existente no se pudo leer se protege su contenido. En Windows se usa el reemplazo de `compat_win.c`. Falta simular un disco lleno en destino. |
| Alta | `src/ui/text.c` sobrescribía directamente punteros con realloc y usaba reservas sin comprobar. Podía bloquear la interfaz con poca memoria. | Se conserva la reserva anterior, se comprueban los buffers de composición, cola, ajuste y rasterizado y se evita subir un bitmap nulo. Puede faltar texto bajo presión extrema. Falta una prueba sistemática de fallos de asignación. |
| Media | Nueve llamadas a strtok compartían estado implícito entre recorridos de subtítulos, reproductores y tráileres. | Se usa strtok_r con estado por recorrido. Se aclaró la precedencia de los condicionales pasados a cJSON_ArrayForEach en filtros y metadatos. |
| Media | Había 686 JSON de traducción antes de ampliar los textos. Android reservaba 64 KiB por archivo durante la copia. | La distribución incluye 11 JSON. Se reutiliza un único buffer de 64 KiB durante la copia completa. Los módulos editables se mantienen en el repositorio. |
| Media | Tres avisos de TV en directo y descarga de actualizaciones aparecían en inglés. | 33 traducciones nuevas. De 528 literales detectables quedan sin entrada Debrid, OK y el separador en los idiomas que lo conservan. Falta revisión lingüística nativa y visual. |
| Media | Se duplicaban versiones y se podían reutilizar archivos de otra versión en compilaciones incrementales. | `tools/native-versions.sh` concentra versiones y SHA-256. Se versionan descargas y marcas de instalación, con invalidación de cachés de CI. |
| Media | Las herramientas Android asumían un host Linux. En Mac, VERSION ocultaba la cabecera de C++ si CPATH terminaba en dos puntos. La SDL local podía carecer de enlace estático. | Selección compartida del NDK, aislamiento de cabeceras y soporte para sdl2-config de Homebrew. Validado con compilación limpia de escritorio en Mac. |

## Resultado medido de la carga de idiomas

Ejecutar `python3 tests/i18n/benchmark.py` desde la raíz con cc y sdl2-config. El mismo binario con optimización O2 ejecuta i18n_init contra ambos formatos. Se descarta la primera llamada y se cronometran 100 repeticiones por idioma con reloj monotónico en Mac ARM64. Cada columna muestra mediana y percentil 95 en milisegundos.

| Idioma | Módulos | Agrupado | Reducción de la mediana |
|---|---:|---:|---:|
| Español | 1,695 / 1,848 | 0,440 / 0,498 | 74 % |
| Portugués de Brasil | 2,654 / 3,123 | 0,600 / 0,684 | 77 % |
| Árabe | 1,747 / 1,886 | 0,473 / 0,543 | 73 % |

Con idénticas traducciones, 697 archivos y 1.043.370 bytes pasan a 11 archivos y 984.437 bytes antes de comprimir. La mediana mide solo la inicialización de traducciones con caché caliente. El idioma inglés usa directamente los originales. El JSON más grande pasa de 27.717 a 121.562 bytes, por lo que hay que medir el pico de memoria de cJSON en TV. Si sube demasiado, dividir únicamente los idiomas afectados.

`tests/i18n/packed_test.py` compara claves, valores y orden, que también afecta a la búsqueda inversa. Se conserva la carga de pt antes de pt-BR. Las pruebas en C se ejecutan con ambos formatos. Se comprobó que los demás recursos coincidían byte a byte, que el modo selectivo de webOS generaba los mismos diccionarios y que se rechazaba un destino con archivos antiguos.

## Dependencias y compatibilidad

| Componente | Base → rama | Alcance |
|---|---|---|
| [SDL2](https://github.com/libsdl-org/SDL/releases/tag/release-2.32.10) | 2.30.9 → 2.32.10 | Android y Windows. iOS y tvOS ya usaban esta versión. |
| [Mbed TLS](https://github.com/Mbed-TLS/mbedtls/releases/tag/mbedtls-3.6.8) | 3.6.2 → 3.6.8 | Android y Windows. curl en Windows mantiene Schannel. |
| [curl](https://curl.se/download.html) | 8.11.0 → 8.24.0 | Android, Windows, iOS y tvOS. Se conservan las bibliotecas de sistema donde corresponda. |

Se cotejaron los SHA-256 de los tres archivos descargados. Se mantuvieron las familias compatibles con el código. SDL3 implicaría revisar eventos, entrada, ventanas y el parche UIKit. Una actualización de Media3 y del entorno Gradle debe pasar las pruebas de reproducción del apartado siguiente.

## Trabajo pendiente y criterios de aceptación

| Orden | Área y evidencia | Acción verificable |
|---|---|---|
| 1 | Android, `MainActivity.copyAssetsIfNew` elimina la copia anterior antes de terminar. | Copiar en un directorio temporal, verificar espacio y conmutar con recuperación. Interrumpir la actualización a mitad y arrancar sin perder recursos ni datos de usuario. Medir instalación, segundo inicio y actualización en API 24, 25 y una actual. |
| 2 | Android, `packaging/android/app/build.gradle` usa Media3 1.5.0 y SDK 35. El flujo de publicación usa NDK 27.2 y AGP 8.7.2. | Evaluar separadamente Media3 y la cadena Gradle, SDK y NDK. Validar HLS, DASH, directo, subtítulos, audio, búsqueda, reanudación, mando, APK por ABI y universal. Verificar el motor P2P y la alineación del ZIP según la [guía de páginas de 16 KiB](https://developer.android.com/guide/practices/page-sizes). |
| 3 | Windows, `tools/windows/build-deps.sh` mantiene mpv, ANGLE de Electron y el cargador Vulkan. | Enlazar con MinGW, medir el tamaño por DLL y probar en máquina limpia, escritorio remoto y GPU con y sin Vulkan. Verificar TLS y actualización portátil antes de sustituir ANGLE o recortar mpv. |
| 4 | iOS y tvOS, `tools/apple/build-deps.sh` mantiene motores distintos y un parche de escenas de SDL. | Generar los dos simuladores y los dos paquetes de dispositivo. Probar reproducción tras bloqueo, cambio de escena, AirPlay y retorno del foco con mando. Probar curl con certificados válidos y caducados. |
| 5 | macOS, `packaging/macos/pack.sh` distribuye frameworks diferentes del escritorio de desarrollo. | Compilar arm64 y x86_64, verificar dependencias con otool y arrancar fuera del árbol fuente. Comprobar actualización desde carpeta instalada e imagen de disco. |
| 6 | webOS copia una selección de recursos desde una IPK base. Tizen usa res/art y un selector de host. | Inspeccionar IPK y paquete Tizen terminados. Medir 20 arranques fríos y calientes en televisores de poca memoria, pico de RSS, primer foco y tiempo hasta la primera imagen. Probar árabe y portugués brasileño sin conexión. |
| 7 | `tools/build.sh` recompila toda la app cuando cambia una cabecera y reutiliza bibliotecas de terceros si existen. | Generar dependencias por objeto con -MMD y guardar huella de compilador, opciones, SDK y fuentes de terceros. Verificar recompilación mínima y equivalencia con compilación limpia. |
| 8 | `src/core/nuvio.c` carga el historial de identificadores sin límite explícito. `store.c` admite hasta 1 GiB. | Medir perfiles grandes y limitar por formato. Distinguir error de lectura de cuenta vacía para impedir sincronizaciones destructivas. Probar ficheros truncados y recuperación. |
| 9 | `src/screens/player.c` tenía 11.708 líneas en la base. El tratamiento de subtítulos, audio y controles comparte estado. | Extraer primero la selección de idiomas como función pura. Cubrir lista vacía, pista forzada, preferencia personalizada, modo accesible y cambio de episodio antes de mover el dibujo. |
| 10 | `src/ui/text.c` reserva varios vectores por línea y conserva resultados en caché. | Medir asignaciones y p95 al desplazarse. Reutilizar espacios de trabajo por hilo si mejora el perfil. Forzar fallos por reserva y comprobar que el texto reaparece, sin entradas vacías permanentes ni bloqueos. |
| 11 | `tools/i18n-check.py --missing` solo ve literales directos. | Añadir inventario de textos construidos desde tablas y revisión visual con tamaño máximo. Verificar que los avisos largos permiten entender el siguiente paso con mando y sin ratón. |
| 12 | El flujo de PR cubre parcialmente los instaladores. | Añadir pruebas sin firma con extracción de cada paquete, lista de recursos, fallo de Gradle y de verificación, y comprobación de arquitecturas. Bloquear publicación si falta un binario requerido. |

## Validación reproducible y límites

- `SB_ASAN=1 ASAN_OPTIONS=detect_leaks=0 bash tests/run-all.sh` completó 36 de 36 grupos con AddressSanitizer y UBSan. En Mac se usó Bash de Homebrew y DYLD_FALLBACK_LIBRARY_PATH para SDL. La detección de fugas quedó desactivada. No incluye las pruebas manuales que el propio script excluye.
- `bash tools/build.sh desktop --clean` y compilación incremental final correctas. Android compiló SDL2, Mbed TLS, curl y libmain para arm64-v8a y armeabi-v7a con NDK 30.0.16248370 y API 24. llvm-readelf mostró 0x4000 en los segmentos LOAD de libmain, libSDL2 y libcurl de ARM64.
- Java compiló con javac --release 17, android.jar de API 36, Media3 1.5.0 y BuildConfig de prueba. Hubo avisos de anotaciones y APIs obsoletas. No equivale al ensamblado de Gradle con SDK 35.
- `tools/ci/win-syntax.sh` con Zig para x86_64-windows-gnu compiló 117 unidades sin enlace. Hubo avisos de redefinición de _WIN32_WINNT. Se validaron sintaxis Bash, Python y YAML y el diff de Git.
- Sin claves de Nuvio, sin motor externo P2P, sin firma ni pruebas de reproducción real. Se debe repetir la matriz al combinar las PR anteriores, especialmente en red, TMDB y CI. Para aislar regresiones, la rama separa los cambios por tema en commits independientes.
