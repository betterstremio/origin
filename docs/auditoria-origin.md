# Auditoría de Origin · 13 de diciembre de 2026

**Decisión recomendada.** Antes de ampliar las funciones del reproductor, cerrar los fallos de persistencia y de arranque parcial. Después, medir el recorrido desde abrir Origin hasta ver el primer fotograma y corregir los estados donde la interfaz confunde un fallo con una lista vacía. Conservar como referencia el consumo y los tiempos por dispositivo.

## Cómo leer este informe

- **Base** · [main en 4f0f87ef](https://github.com/betterstremio/origin/tree/4f0f87ef) frente a [v3.2.1 en de1bc17b](https://github.com/betterstremio/origin/tree/de1bc17b). Hay 271 archivos distintos, 96 en `src/`. Los números de línea corresponden a **main**, incluso si se abre el informe desde una copia de 3.2.1.
- **Cobertura** · Ocho destinos de compilación, 47 etiquetas Git, las siete incidencias abiertas y los siete PR abiertos al consultar GitHub. Inspección dirigida del código actual y comparación automatizada de cuatro patrones históricos. El anexo registra cada revisión. Las etiquetas antiguas tienen alcance estático. No se ha revisado línea por línea cada dependencia ni se ha ejecutado cada binario.
- **Evidencia** · «Código» identifica una ruta concreta. «Riesgo» requiere una condición o una medición para conocer el impacto. «Reporte» procede de GitHub y necesita reproducción. «Propuesta» expresa un objetivo de producto. Las pruebas unitarias no certifican el hardware, la percepción de fluidez ni la calidad audiovisual.
- **Prioridad** · P1 antes de la siguiente publicación por riesgo de pérdida de estado, bloqueo o reproducción incorrecta. P2 siguiente ciclo por rendimiento o fricción. P3 trabajo de producto o mantenimiento. No hay un incidente crítico reproducido en dispositivo en esta auditoría.

## 1. Correcciones prioritarias

### P1.01 · Confirmar el cierre de sesión en almacenamiento

**Código** · `src/core/stremio.c:224–237`, `src/core/nuvio.c:330–331`, `src/core/store.c:630–664`. Al salir de la cuenta se llama a `store_flush()` y luego a `store_forget_copies()` sin comprobar el resultado del guardado. Si el disco rechaza la escritura, el fichero principal puede conservar la sesión anterior. Se mantiene la intención de reintentar en memoria, pero se puede cerrar el proceso antes de hacerlo. El borrado de las copias también descarta los errores de `remove`.

**Cambio** · Devolver el estado a la interfaz, mantener la cuenta inaccesible en la sesión actual, reintentar la invalidación local y comunicar si sigue pendiente. Definir qué hacer con las copias antiguas y con el espejo de tvOS. Evitar restaurar una sesión revocada desde la copia de recuperación.

**Cierre** · En perfiles de prueba Stremio y Nuvio, simular falta de espacio, fallo de sustitución y reinicio inmediato. Verificar que nunca se confirma una salida que no se pudo guardar, que el reintento persiste y que otro perfil conserva su biblioteca. Repetir con el espejo de tvOS y con la caché eliminada.

### P1.02 · Evitar que el índice de caché se quede bloqueado bajo presión de memoria

**Código** · `src/core/store.c:324–377`. Si falla la reserva de `cix_grow`, se conserva la tabla anterior. `cix_put` continúa mientras haya capacidad asignada. Si se agotan las posiciones nunca usadas, el bucle que busca una posición vacía no tiene límite y mantiene `cixMu`. Incluso si recuerda una posición borrada, espera a encontrar una vacía. Lectura y borrado sí acotan el recorrido.

**Cambio** · Limitar el sondeo a una vuelta, reutilizar la primera posición borrada y degradar el índice si no se puede insertar. Distinguir índice parcial de ausencia de fichero. Publicar `cixReady` con operaciones atómicas o bajo el mismo mutex en todos los accesos. Hoy es `volatile` y se comparte entre hilos (311, 406, 813, 957, 1007).

**Cierre** · Prueba unitaria con tabla pequeña, fallos de reserva controlados, borrados y consultas concurrentes. Cada operación debe terminar, liberar el mutex y mantener contadores coherentes. Repetir con ThreadSanitizer en un host compatible.

### P1.03 · Arrancar con menos trabajadores o mostrar un error recuperable

**Código** · `src/main.c:935–938`, `src/ui/img.c:935–946`, `src/core/net.c:1035–1039,1317–1349`, `src/core/store.c:960–965`.

| Si falla… | Consecuencia posible | Cambio y prueba de aceptación |
|---|---|---|
| Creación de hilo de imágenes | Se llama a `pthread_detach` con un identificador sin inicializar y se anuncia el número solicitado | Contar altas reales, separar solo hilos creados y probar fallo del primero, del último y de todos. La aplicación debe seguir respondiendo. |
| Carga o inicialización de curl | `net_init` devuelve cero y el arranque ignora el resultado | Exponer un modo sin conexión con reintento. Verificar que Inicio y Acceso abandonan el indicador de carga. |
| Único lector de disco | `net_file` puede seguir aceptando trabajo sin consumidor | Comprobar la disponibilidad y terminar cada petición con error o alternativa. Simular ausencia del lector y abrir una ficha en caché. |
| Exploración inicial de caché | El índice puede quedarse sin inicializar y el contador en −1, lo que inhibe la poda ordinaria | Reprogramar la exploración con espera creciente, registrar una vez el fallo y probar que recupera el límite sin reiniciar. |

### P1.04 · Terminar las solicitudes rechazadas antes de entrar en la cola

**Código** · `src/core/net.c:195–216,975–999` reserva ocho solicitudes de emergencia. Si se agotan, `net_file` devuelve cero y no se ejecuta la función de respuesta. `src/core/stremio.c:1622` retorna igualmente y `src/core/anilist.c:461,510` entrega el trabajo sin verificar el identificador. Revisar también `anime_map.c:258` y `anime_page.c:628`. En `stremio.c:3527` ya hay un ejemplo de tratamiento del rechazo.

**Cambio** · Documentar un único contrato de propiedad. Si no se acepta la lectura, continuar con la red cuando corresponda o completar con un error y liberar el trabajo una sola vez. **Cierre** · Dobles de prueba que devuelvan cero, éxito y cancelación. Verificar una sola finalización, sin contador pendiente ni pantalla bloqueada.

### P1.05 · Evitar que TMDB y Trakt confirmen una escritura incompleta

**Código** · `src/core/tmdb.c:152–164` y `src/core/trakt.c:39–51` comprueban `fwrite` pero ignoran el resultado de `fclose` antes de renombrar el temporal. Un error tardío puede sustituir la configuración válida. La incidencia [#42](https://github.com/betterstremio/origin/issues/42) no demuestra que esa sea su causa.

**Cambio** · Compartir una rutina de escritura que compruebe el cierre y gestione el temporal si falla el reemplazo. Distinguir en pantalla credencial rechazada, servicio inaccesible y fallo local de persistencia. **Cierre** · Inyectar error de cierre con datos ficticios. La clave anterior debe seguir siendo válida tras reiniciar. Verificar además 401, 403, 429, 5xx y desconexión sin incluir secretos en los registros.

### P1.06 · No perder órdenes de liberación del reproductor Tizen

**Riesgo** · `src/platform/tizen/video_tizen.c:70,95–100,199,226`. A partir de 64 órdenes se descartan órdenes ordinarias. A 128, si todas son cierres, existe una ruta que descarta otro cierre. `drop` pierde la referencia tras encolarlo. Falta demostrar si el flujo normal puede alcanzar ese estado dado el aplazamiento de aperturas.

**Cambio** · Probar el límite con un reproductor simulado lento. Garantizar que quien entrega el recurso conserva la responsabilidad hasta que el consumidor acepte el cierre. Agrupar cambios redundantes de posición o ventana. **Cierre** · Un cierre por cada reproductor creado, cero referencias pendientes al finalizar, sin bloquear el hilo de interfaz ni procesar callbacks de la generación anterior.

## 2. Rendimiento y consumo

### Qué se sabe y qué conviene medir

`perf/history.jsonl` contiene siete registros de Windows, seis con resultado FAIL y uno PASS. Hay ejecuciones experimentales con decodificación ralentizada o precarga desactivada. No permiten atribuir una regresión a 3.2.1. `perf/budget.json` declara umbrales iniciales para C1, emulador, Windows y Windows con dos CPU. El flujo de pruebas no ejecuta `perf_check.py`. Falta una serie comparable por versión y aparato.

| Prioridad y zona | Evidencia actual | Experimento y criterio de decisión |
|---|---|---|
| P2 · Arranque webOS | `plat_webos.c:377–395` consulta el idioma con espera configurada de 1500 ms. Es un límite, no una medición. `main.c:952` inicializa traducciones. | Comparar #194 con main, servicio inmediato, tardío y ausente. Medir primer menú navegable. Mantener idioma manual y verificar subtítulos y audio al pasar de pt-BR a pt-PT. |
| P2 · Portadas | `ui/img.c:686–705,927–945` usa hasta 20 s por descarga, seis trabajadores por debajo de 1200 MB y un límite separado de decodificación. Guarda ausencias 404/410 un día. | Desplazar diez filas, invertir dirección y abrir Detalle con varios servidores lentos. Registrar espera visible frente a precarga, bytes descartados y tiempo hasta portada. Priorizar lo visible y cancelar tareas obsoletas sin multiplicar peticiones. |
| P2 · Memoria agregada | `core/net.c:233–317` limita por respuesta, con 32 MiB por defecto y posibles límites específicos. El carril lento admite 16 o 32 transferencias si usa multi. | Medir bytes realmente reservados entre red, JSON, imágenes y vídeo a la vez. Aplicar presión inversa primero a las vistas previas. Mantener operativas las órdenes de pausa y salida. No sumar máximos como si fueran memoria ya consumida. |
| P2 · Lecturas de disco | `core/net.c:942–962` usa el tamaño del archivo para reservar y leerlo entero. | Definir topes por clase de dato y tratar una copia excesiva o truncada como fallo de caché. Medir el tiempo hasta recuperar la ficha y el pico de memoria. |
| P2 · Bibliotecas grandes | `core/store.c:668–691` serializa el árbol en el hilo que llama a `store_pump`, aunque otro hilo escriba. Al ir al fondo se hace un guardado explícito en `core/app.c:2684`. | Probar 100, 1000 y 10 000 títulos. Separar tiempo de serialización, espera y escritura. Si rompe el presupuesto de fotograma, agrupar cambios y evaluar instantáneas inmutables con generación. Conservar el guardado al suspender. |
| P2 · Reposo | `main.c:1383–1399,1530–1545` espera hasta 75 ms en segundo plano. En táctil en reposo son esperas de 40 ms con redibujo cada 500 ms. | Medir CPU y energía diez minutos en Inicio, Ajustes y pausa. Probar despertar por evento de red o imagen. Aceptar solo si baja el consumo sin retrasar el primer gesto, el mando o el subtítulo. |
| P2 · Búfer de vídeo | `platform/windows/video_win.c:405–411` y `platform/apple/video_apple.c:421–451` ofrecen techos de 1 o 2 GiB con búfer ampliado. En iOS y tvOS se ajustan a memoria con suelo de 150 MiB. | En Windows y Mac de poca memoria comparar límites dinámicos y fijos con vídeo de alto bitrate. Exponer segundos realmente almacenados. Conservar el valor previo si aumentan las interrupciones. |
| P2 · Conversión y P2P | `core/stallwatch.h` excluye pausas, saltos y carga inicial. El último cambio de main amplía conexiones para ficheros pesados en webOS. | Medir por separado espera de origen, conversión, llenado y primera imagen. Comparar una y varias conexiones sobre el mismo contenido autorizado. Evitar aumentar concurrencia si el cuello es el decodificador. |

### Protocolo reproducible propuesto

1. Fijar hardware, resolución, refresco, versión del sistema, compilación, perfil sintético, catálogo, idioma, red y vídeo local de referencia. Alternar versión publicada y candidata en el mismo aparato para reducir el efecto de temperatura y cachés.
2. Separar arranque en frío de visita en caliente. Hacer 30 repeticiones por escenario crítico y mantener el número de muestras junto a cada percentil. Registrar mediana, p95, máximos, errores y dispersión. Para p99 de fotogramas usar trazas largas, no 30 arranques.
3. Medir desde la pulsación hasta el primer cambio visible y hasta completar la tarea. Seguir Inicio → desplazamiento → ficha → fuentes → primer fotograma → salto ±10 s → subtítulos → volver. Repetir sin red y tras suspender.
4. Objetivos **propuestos** para calibrar en cada gama: respuesta visual p95 ≤100 ms, fotograma p95 ≤16,7 ms a 60 Hz o ≤33,3 ms a 30 Hz, cero bloqueos al volver. Como referencia existente, C1 en caliente T250 pide `ttf.p95` ≤150 y `ready` ≥95. Registrar también RSS máximo, memoria gráfica cuando esté disponible, fotogramas perdidos, MB transferidos y segundos de rebuffer por hora.
5. Conservar trazas anonimizadas y versión exacta. Investigar empeoramientos superiores al 10 % repetidos en tres tandas comparables. Calibrar antes de bloquear publicaciones por ruido. En CI general ejecutar las pruebas deterministas y reservar las mediciones de TV para hardware controlado.

## 3. Uso cotidiano, accesibilidad y privacidad

### Mejoras con un punto de partida concreto

| ID | Hallazgo y efecto | Cambio recomendado | Validación |
|---|---|---|---|
| P2.01 | En `screens/search.c:624–627,1348–1363` se distingue el fallo de todas las fuentes. En `phone_search.c:209–213`, al terminar sin resultados se muestra «Nothing found.» incluso si hubo un fallo total. | Exponer el estado compartido a la vista táctil. Ofrecer «Reintentar» sin borrar consulta, filtros ni teclado elegido. | Simular resultados vacíos válidos, fallo total, fallo parcial y búsqueda de canales sin proveedores compatibles. Mismo diagnóstico en TV y móvil. |
| P2.02 | La pantalla táctil ofrece reintento en `phone_streams.c:808–816`. El bloque de lista vacía de TV en `streams.c:1287–1303` distingue filtros e idioma pero no ofrece la misma acción. | Dar foco a «Reintentar» si terminó con error y a «Mostrar todas» si hay fuentes ocultas. Conservar serie, episodio y proveedor. | Con el mando, recuperar la lista sin salir de la ficha. Fallar un proveedor y verificar que permanecen los demás. |
| P2.03 | `core/tmdb.c:224–252` traduce un fallo de escritura a `TK_NET`. La página del móvil en `httpd.c:272–286` llega a sugerir cambios de DNS. Trakt ya trata el 507 por separado (314–325, 587–595). | Propagar el error de almacenamiento también en TMDB. Indicar «El televisor no ha podido guardar la clave» y ofrecer reintento. Evitar recomendar DNS sin diagnóstico. | Sin espacio, el mensaje debe hablar de almacenamiento. Sin conexión debe hablar de conexión. Tras corregirlo debe funcionar sin reintroducir la clave durante la misma operación. |
| P2.04 | `core/httpd.c:272–285,314–326` envía claves de servicios en la URL de una petición GET. La URL puede quedar en herramientas de diagnóstico o registros intermedios. | Migrar el envío local a un cuerpo de petición, impedir almacenamiento en caché, revisar la protección del transporte y mantener las claves fuera de trazas y mensajes. | Con credenciales ficticias, comprobar que no aparecen en URL, registros, vistas previas ni paquetes de soporte. Probar desconexión y caducidad de la sesión de emparejamiento. |
| P2.05 | `core/applog.c:534–557,697–702,997–1004` filtra y sella registros. La ventana reciente puede perder el contexto de arranque. | Conservar un resumen acotado de versión, modelo, resolución, memoria y cambios de estado. Mostrar al usuario categorías y destino antes de compartir. | Generar una sesión larga con datos sintéticos. Verificar que se conserva el inicio, se ocultan credenciales y cancelar no transmite nada. |
| P2.06 | `screens/board.c:133` documenta rotación automática cada cuatro segundos. La interfaz se dibuja a medida. No se encontró una integración explícita con VoiceOver o TalkBack en el código examinado. | Añadir reducción de movimiento, pausa del carrusel al enfocar y etiquetas semánticas para acciones clave. Probar primero Acceso, Buscar, Reproducir y Volver. | Completar esos recorridos con lector de pantalla en teléfonos reales, mando sin puntero en TV y teclado en escritorio. Comprobar foco visible, contraste y texto ampliado. |
| P2.07 | `docs/compatibility.md` se centra en webOS y su tabla llega a 25. El README enlaza novedades de 3.0.0. Hay un reporte de webOS 26. | Publicar una matriz por paquete, versión mínima, última versión probada, limitaciones, instalación, actualización y recuperación. Separar «probado» de «por comprobar». | Un usuario de cada familia debe identificar su paquete y el método de actualización sin abrir el código. |

### Recorridos de producto para probar con usuarios

Son propuestas de evaluación. No se realizaron entrevistas ni pruebas de usabilidad con participantes.

- **Primera apertura y cuentas** · Probar QR caducado, móvil sin conexión y cambio Stremio/Nuvio. Aprovechar el reintento táctil existente en `screens/login.c:748–751`. Medir tiempo hasta el primer título reproducible, abandonos y mensajes que obligan a consultar ayuda.
- **Inicio y navegación** · Volver desde una ficha debe recuperar fila, tarjeta y posición. Si la tarjeta desaparece durante una actualización, elegir la vecina más próxima. Probar tras rotación, cambio de perfil, cambio de idioma y vuelta desde el salvapantallas.
- **Biblioteca y descubrimiento** · Diferenciar la colección importada de Nuvio (`core/collections.h`) y la lista personal (`core/saved_collections.h`). Explicar qué se sincroniza y dónde. Probar dos perfiles con nombres de lista iguales, edición, duplicados y borrado. En Descubrir, indicar el proveedor cuando coincidan dos géneros.
- **Fuentes y reproducción** · Mostrar por qué se eligió una fuente automática, idioma disponible y limitaciones conocidas. Mantener las opciones ya existentes en `player.c:8144` para reintentar o cambiar. Tras cambiar, verificar posición, audio y subtítulos. Evitar ciclos de reintentos sin salida.
- **Subtítulos** · Vista previa al cambiar tamaño, posición, contraste y retraso. Separar «no hay pista», «el complemento no respondió» y «sin referencia fiable para sincronizar». Probar caracteres árabes, hebreos, CJK, acentos y líneas largas sobre imagen clara y oscura.
- **Televisión en directo** · Diferenciar canal sin señal, servicio caído y lista vacía. Probar cambio rápido entre diez canales, retorno al último y regreso a contenido bajo demanda. Comprobar que no se heredan HDR, posición ni audio del canal anterior.
- **Ajustes y perfiles** · Mostrar el alcance de cada cambio (dispositivo, perfil o cuenta), resaltar ajustes modificados y permitir restablecer una sola sección. Probar bloqueo parental tras cambiar de perfil, suspender y abrir un enlace directo.

## 4. Plan por plataforma

Los dos números son los valores iniciales `SB_CACHE_MB` / `SB_IMG_BUDGET_MB` de `src/platform/<destino>/target.h`. No equivalen al consumo total ni constituyen mediciones. Las variantes Android comparten destino y requieren pruebas distintas.

| Destino | MB | Prioridad y trabajo específico | Evidencia para darlo por bueno |
|---|---:|---|---|
| LG webOS | 80 / 40 | P1 reproducir #77, #21 y #164 por separado. P2 cronometrar idioma y recuperación de foco, probar caché USB. | C1, G1 y equipo con webOS 26 si está disponible. Guardar cambios de superficie, viewport, HDR, tasa de lectura y memoria con tiempos relativos. Probar retirada controlada del USB en una unidad de pruebas. |
| Samsung Tizen | 80 / 40 | P1 revisar P1.06 y #200. P2 comprobar pista alternativa, reanudación, teclado y mando. | Paquete en dos generaciones de TV. Alternar pistas y abrir/cerrar 100 veces. Contabilizar decodificadores liberados y memoria al final. |
| Android TV, Google TV, Fire TV | 400 / 96 | P1 en main `MainActivity.java:335` convierte Play en Play/Pausa. Ver #201. P2 avisos de memoria, pérdida de audio y retorno desde Home. | Dispositivo de 1–2 GB y otro moderno. Play dos veces debe continuar reproduciendo. Pausa dos veces debe quedar pausado. Comprobar liberación de caché al regresar tras 30 s. |
| Android móvil y tableta | 400 / 96 | P2 teclado, gestos, auriculares, rotación, cámara frontal, ahorro de batería y pantalla encendida solo cuando corresponde. | Buscar, abrir, girar y volver sin perder texto. Probar gesto cancelado al suspender, controles con escala de letra grande y tableta a ambos lados de 600 dp. |
| iOS y iPadOS | 200 / 64 | P2 revisar zonas seguras, cambios de tamaño, audio en segundo plano, #191 y entrega de actualización a instalador externo. | Teléfono y tableta en ambas orientaciones. Validar velocidad 0,75×, 1× y 2×, pausa al salir, controles bloqueados durante carga y retorno sin salto antiguo. |
| tvOS | 400 / 96 | P1 `plat_tvos.c:58` usa Library/Caches. Validar #215 y cierre de sesión. P2 teclado nativo y Siri Remote. | Simular purga de caché tras guardar y tras salir. Restaurar solo lo permitido en cada caso. Comprobar desplazamiento único por gesto corto y continuidad del foco. |
| macOS | 400 / 192 | P1 ensayar actualización interrumpida y restauración en `update_macos.c:295–357`. P2 #218, reposo a alta frecuencia, pantallas externas y controles multimedia. | Intel y Apple Silicon. Ensayar actualización en copia de prueba, sin permisos, sin espacio y con dos instancias. La versión anterior debe poder abrirse y los directorios ajenos quedar intactos. |
| Windows | 400 / 96 | P2 vídeo acelerado y por CPU, escalado 125–200 %, HDMI, memoria del búfer y actualización instalada frente a portátil. | Repetir sesión a dos CPU y en hardware real. Cambiar salida de audio en pausa, conectar otro monitor y comprobar foco, tamaño, sincronía y retorno tras actualizar. |
| Desktop de desarrollo | 400 / 96 | P3 usar para pruebas visuales, foco y fallos simulados. `video_desktop.c:1–4` simula un reloj y admite fallos de prueba. | Capturas comparables con perfil fijo, `SB_FORM=phone`, distintas resoluciones y RTL. Reservar decodificación, HDR y sincronía para los dispositivos reales. |

## 5. Seguimiento de incidencias y PR

### Incidencias abiertas

| Reporte | Prueba discriminante | Criterio de cierre |
|---|---|---|
| [#77](https://github.com/betterstremio/origin/issues/77) · cortes en archivos grandes, LG C1 | Comparar el mismo archivo de prueba de alto bitrate con acceso local y remoto, conversión activada y desactivada. Separar primer fotograma de paradas posteriores. | Identificar etapa limitante con trazas y comparar interrupciones por hora con 3.2.1 bajo condiciones equivalentes. |
| [#43](https://github.com/betterstremio/origin/issues/43) · salto corto congelado | Comparar ±10 s frente a ±45 s dentro y fuera del búfer, también en pausa. Medir posición pedida, notificada y primer fotograma nuevo. | Tras 20 saltos aislados y una ráfaga, terminar en el último destino o informar de un error recuperable. Sin reiniciar desde cero. |
| [#42](https://github.com/betterstremio/origin/issues/42) · credenciales | Separar formato, respuesta del proveedor y escritura local según P1.05 y P2.03. | Mostrar la causa correcta y conservar la configuración previa ante errores. |
| [#25](https://github.com/betterstremio/origin/issues/25) · SubtitleSync ausente | Revisar manifiesto, compatibilidad del tipo de vídeo y petición con y sin hash, tamaño y nombre. `core/subs.c:719,904–907` ya maneja metadatos adicionales. | Con complemento de prueba compatible, distinguir ausencia de petición, respuesta vacía, pista rechazada y error de descarga. |
| [#21](https://github.com/betterstremio/origin/issues/21) · alternancia SDR/HDR | Registro desde webOS 26 y Origin 3.0.8. Comparar señal estable, metadatos oscilantes y cambio legítimo de canal. Revisar `video_webos.c:265–280,761`. | Evitar oscilaciones sin impedir el cambio real. Si se propone estabilización temporal, medir el retraso añadido. |
| [#164](https://github.com/betterstremio/origin/issues/164) · imagen pequeña | Reproducir en G1 actual tras suspender, abrir Home y cambiar resolución. Registrar dimensiones de superficie, dibujo y viewport en el mismo instante. | Confirmar una recurrencia antes de atribuirla al controlador. Medir coste por fotograma con y sin #166. |
| [#86](https://github.com/betterstremio/origin/issues/86) · colecciones, géneros y TV | Comparar las funciones actuales de `board.c`, `phone_home.c:550–658` y los dos modelos de colecciones con cada petición. | Dividir en tareas pendientes verificadas. No duplicar pestañas existentes. Probar creación, edición, navegación por géneros y acceso directo a canales en TV y móvil. |

### Cambios que ya tienen rama propia

Ninguno de estos PR se cuenta como integrado en la base auditada. Verificar el estado en GitHub antes de abrir trabajo duplicado.

| PR | Qué revisar antes de integrarlo |
|---|---|
| [#191](https://github.com/betterstremio/origin/pull/191) | Cola ordenada, velocidad efectiva, pérdida de línea temporal y órdenes mientras la app está fuera. Prueba real de los controles del sistema. |
| [#194](https://github.com/betterstremio/origin/pull/194) | Respuesta tardía de idioma, primer arranque, idioma manual y ausencia de recarga si la respuesta coincide. |
| [#200](https://github.com/betterstremio/origin/pull/200) | Compatibilidad del cargador con las bibliotecas reales del paquete, manejo de fallos y liberación de recursos en TV. |
| [#201](https://github.com/betterstremio/origin/pull/201) | Validar el recorrido real del mando por Android y SDL. La prueba de código Java y manejador nativo cubre solo parte de la integración. |
| [#215](https://github.com/betterstremio/origin/pull/215) | Reintento al preparar y guardar la instantánea, incluida la inserción fallida de una clave. Comprobar el resultado después de matar el proceso. |
| [#218](https://github.com/betterstremio/origin/pull/218) | Confirmar bloqueo de la carpeta de trabajo, nombres exactos y conservación de directorios no relacionados. |
| [#166](https://github.com/betterstremio/origin/pull/166) | Mantener en espera de evidencia específica del G1. Si se reproduce, comparar el coste de consultar GL por fotograma con hacerlo tras eventos de superficie. |

## 6. Verificación, pruebas y mantenimiento

### Resultados obtenidos

Host macOS 27.2.1 arm64, Apple Clang 21.0.0. Se exportó cada revisión en una carpeta limpia con `git archive`. No se incluyeron cambios locales ni ramas de PR.

| Comprobación | v3.2.1 | main |
|---|---:|---:|
| Grupos correctos en `tests/run-all.sh` | 17 de 17 | 36 de 36 |
| JSON de `assets/i18n/*.json` analizados | 617 | 686 |
| JSON inválidos o con claves duplicadas dentro del mismo objeto | 0 | 0 |
| Diferencias de conjuntos de marcadores simples entre clave y traducción, excluidas claves con # | 0 | 0 |

El control de idioma compara marcadores como `{n}` en cadenas del primer nivel. No garantiza cobertura de todos los textos, pluralización, orden visual ni que quepan en pantalla. El recuento de grupos indica lo que ejecuta cada versión del script. Las dos versiones tienen suites distintas.

Para repetir, indicar la revisión y ejecutar desde el repositorio en macOS con las dependencias de desarrollo instaladas. Repetir con `rev=4f0f87ef`. En Linux con SDL2 nativa se puede omitir la línea de DYLD.

```bash
set -eo pipefail
rev=v3.2.1
dest="$(mktemp -d)"
git archive "$rev" | tar -xf - -C "$dest"
(
  cd "$dest"
  export DYLD_FALLBACK_LIBRARY_PATH="/opt/homebrew/lib:${DYLD_FALLBACK_LIBRARY_PATH:-}"
  SB_ASAN=1 ASAN_OPTIONS=detect_leaks=0 bash tests/run-all.sh
)
```

El primer intento no pudo usar correctamente los servidores de prueba locales ni cargar SDL3 mediante SDL2-compat. El muestreo de la espera de subtítulos mostró el diálogo de SDL antes de entrar al programa. La repetición con acceso local y la ruta de Homebrew en las shells de prueba terminó correctamente. Se solicitaron AddressSanitizer y UBSan en los scripts que los admiten. La detección de fugas quedó desactivada. No se midieron FPS, consumo energético, RSS del producto, tráfico real ni tiempos de uso en dispositivos.

### Huecos de cobertura y acciones

- **P1 · Persistencia y recursos**. Añadir a `statewrite` fallos de cierre, disco lleno, eliminación y reinicio. Añadir pruebas de crecimiento de índice, saturación de colas y fallo parcial de creación de hilos. Cada prueba debe tener un límite de tiempo y registrar la fase que no terminó.
- **P2 · CI**. `.github/workflows/ci.yml` compila paquetes Apple sin el motor P2P. `tests.yml` ejecuta pruebas C y en PR comprueba sintaxis Windows. Incorporar compilación Android y comprobaciones de los destinos de TV cuando cambien sus adaptadores. Cubrir también cambios exclusivos de empaquetado y Java. Validar arranque e instalación de artefactos candidatos por separado.
- **P2 · Instalación y migraciones**. Generar perfiles sintéticos persistidos por cada familia de formato, incluidas versiones 1.x, 2.x y 3.x. Abrirlos con la candidata sobre copias. Comparar biblioteca, progreso, complementos, preferencias, listas y separación de perfiles. Ensayar migración interrumpida, instalación limpia, actualización sucesiva y recuperación desde copia en la versión anterior.
- **P2 · Integración**. El encabezado de `tests/run-all.sh` excluye pruebas con vídeo real, aplicación completa, datos externos y TV. Programar por separado `tests/dts`, `tests/nuvio/app_test.sh`, `tests/recs --real`, `tests/best/run.sh` y `tests/tizen` con sus requisitos. Evitar credenciales reales en fixtures y artefactos.
- **P3 · Arquitectura**. En main, `player.c` tiene 11 708 líneas, `board.c` 4898 y `settings.c` 3857. Priorizar la separación de políticas de reintento, selección de fuente y estado de búsqueda compartido. Añadir pruebas de comportamiento antes de mover código. Extraer de una en una las reglas que hoy divergen entre TV y móvil.
- **P3 · Herramientas**. Documentar SDL2-compat en macOS y ejecutar una comprobación mínima de dependencias antes de la suite. Detectar si el servidor local de pruebas no arranca, conservar su salida de error y distinguir fallo de infraestructura de fallo de rango HTTP.

### Orden sugerido de entrega

1. **Núcleo y cuentas** · P1.01–P1.05, con pruebas de regresión que fallen antes de la corrección. Validar #215 en paralelo con el cierre de sesión.
2. **Reproductores** · P1.06, #201 y los reportes #43, #77 y #21. Cerrar solo lo reproducido con pruebas antes y después. Mantener el tratamiento independiente de #164.
3. **Experiencia** · Unificar estados de búsqueda y fuentes, mejorar la configuración de servicios y revisar el envío de datos. Probar los recorridos con usuarios de TV, móvil y escritorio.
4. **Rendimiento y publicación** · Capturar referencias por aparato, probar #194 y los límites de memoria. Publicar compatibilidad y resultados junto a cada versión. Repetir mediciones en cada cambio de motor o decodificador.

## Anexo · Comparación histórica completa de las etiquetas disponibles

La tabla identifica **presencia textual**. Una marca indica dónde conviene revisar el código de una rama mantenida. No prueba que el fallo se haya manifestado en ese binario ni que todas las plataformas de la etiqueta ejecuten esa ruta. Por ejemplo, una etiqueta Android también contiene fuentes de webOS. Un hueco puede deberse a otra ruta o a un cambio de nombre.

- **I** · En `src/ui/img.c` aparece la creación de `worker` seguida directamente de `pthread_detach(t)` sin condicional en esa secuencia. Presente en las 47 etiquetas.
- **L** · En `src/platform/webos/plat_webos.c` coinciden `getSystemSettings`, `localeInfo` y `1500` en la misma línea. Presente en las 47 etiquetas.
- **B** · `src/screens/phone_search.c` contiene `search_busy()` y no contiene el literal `Search is unavailable`. Aparece desde v2.1.7. Es un indicador para contrastar con la vista de TV.
- **N** · `src/main.c` contiene la llamada independiente `net_init(p);` al inicio de una línea, permitiendo sangría. Aparece desde v2.1.9.

Los recuentos se obtienen con `git ls-tree -r --name-only` por etiqueta. «Fuentes» cuenta archivos .c, .m y .cpp bajo src. «Scripts» cuenta rutas tests/…/run.sh, no grupos ejecutados. Para reproducir las marcas, leer los cuatro archivos con `git show <etiqueta>:<ruta>`. Los identificadores son los ocho primeros caracteres del commit al que apunta cada referencia.

| Referencia | Commit | Fuentes | Scripts | Marcas |
|---|---|---:|---:|---|
| android-v1.0.1 | 944e44f1 | 80 | 3 | I L |
| android-v1.0.2 | 73768e84 | 80 | 3 | I L |
| android-v1.0.3 | d4512653 | 80 | 3 | I L |
| v1.0.0 | 00d30718 | 73 | 2 | I L |
| v1.0.0-better.1 | b94b5e4d | 76 | 3 | I L |
| v1.0.1 | 81a35758 | 76 | 3 | I L |
| v2.0.0 | aa029ed5 | 82 | 4 | I L |
| v2.0.1 | f09cd499 | 82 | 4 | I L |
| v2.0.2 | 28c53f59 | 83 | 4 | I L |
| v2.0.3 | 33faa115 | 83 | 4 | I L |
| v2.1.0 | da4ef373 | 86 | 5 | I L |
| v2.1.1 | 43750230 | 86 | 5 | I L |
| v2.1.2 | ed295889 | 86 | 5 | I L |
| v2.1.3 | 9644e208 | 93 | 5 | I L |
| v2.1.4 | 3bfc3e37 | 93 | 5 | I L |
| v2.1.5 | bbb7d813 | 93 | 5 | I L |
| v2.1.6 | e12b4890 | 93 | 5 | I L |
| v2.1.7 | 0d4095c9 | 102 | 5 | I L B |
| v2.1.8 | 243df2c6 | 102 | 6 | I L B |
| v2.1.9 | 4c61d7ff | 102 | 6 | I L B N |
| v2.1.10 | f69d86dc | 102 | 6 | I L B N |
| v2.1.11 | f07ed4c9 | 102 | 6 | I L B N |
| v2.1.12 | e3c51661 | 102 | 6 | I L B N |
| v3.0.0 | fe389122 | 117 | 6 | I L B N |
| v3.0.1 | 097fc4ba | 117 | 6 | I L B N |
| v3.0.2 | c2a9843d | 118 | 6 | I L B N |
| v3.0.3 | 8fb3b197 | 121 | 6 | I L B N |
| v3.0.4 | 4e710fb5 | 121 | 6 | I L B N |
| v3.0.5 | f88d79d5 | 121 | 6 | I L B N |
| v3.0.6 | 272e7090 | 121 | 6 | I L B N |
| v3.0.7 | 9f41177f | 121 | 6 | I L B N |
| v3.0.8 | 73ec3aef | 121 | 6 | I L B N |
| v3.0.9 | 401f955d | 121 | 6 | I L B N |
| v3.0.10 | 2d2a502f | 121 | 6 | I L B N |
| v3.0.11 | d6937ad5 | 121 | 6 | I L B N |
| v3.0.12 | 547c385b | 122 | 7 | I L B N |
| v3.0.13 | 933981a3 | 123 | 7 | I L B N |
| v3.0.14 | 194c433f | 123 | 7 | I L B N |
| v3.0.15 | aad5809b | 123 | 7 | I L B N |
| v3.0.16 | e7a71aee | 127 | 9 | I L B N |
| v3.0.17 | aff48b73 | 127 | 9 | I L B N |
| v3.0.18 | e69ad86c | 127 | 9 | I L B N |
| v3.0.19 | 9c4d6266 | 127 | 10 | I L B N |
| v3.0.20 | b241e38c | 127 | 10 | I L B N |
| v3.1.0 | 81ca31bf | 139 | 13 | I L B N |
| v3.2.0 | 2b5376e2 | 142 | 16 | I L B N |
| v3.2.1 | de1bc17b | 142 | 16 | I L B N |
| origin/main | 4f0f87ef | 148 | 34 | I L B N |
