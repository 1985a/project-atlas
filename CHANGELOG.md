# Changelog

## Sin publicar

### Portátiles, emisoras y dependencias (2026-12-27)
- La ventana cabe en pantallas pequeñas. Antes exigía 1584x752 como mínimo y en un portátil de 1080p con escala del 125 % o el 150 % quedaba cortada. Ahora se adapta hasta 640x400: las tarjetas y los botones se recolocan, la barra de título y el menú pasan a iconos cuando falta sitio, y al abrirse nunca es mayor que la pantalla.
- Ecualizador con emisoras de internet en MPD: antes decía «sin género, artista ni carpeta conocidos» y no reaccionaba al cambiar la canción. Ahora usa el género que anuncia la emisora, luego el artista de cada canción, después un género claro en su nombre (una emisora llamada «From the house» no es música house) y, si no hay pistas, el preset nuevo `Atlas_Radio`. Si la búsqueda en internet está activada, se pregunta el género al servidor de la propia emisora y se busca el nombre del artista.
- Nombre de la tarjeta: en lugar de «Built-in Audio» se ve el chip real (p. ej. «Realtek ALC3246») en toda la ventana y en `audio-profile devices`, también cuando hay dos tarjetas con el mismo nombre genérico.
- Portátiles: al enchufar unos auriculares, Atlas pregunta si usarlos o seguir por los altavoces integrados. Antes el selector de salida solo funcionaba con tarjetas que declaran auriculares en la Hardware DB; ahora vale cualquier tarjeta con altavoces y auriculares en PipeWire. La base de volumen no toca los controles que PipeWire mueve al cambiar entre ellos.
- Bajar la música también con un juego o un emulador abierto (RetroArch, Steam…): antes solo con vídeos y llamadas. Se puede quitar en Opciones o con `duck with-games off`.
- Bajar la música viene encendido de fábrica (si lo tenías puesto o quitado, se respeta).
- Página Efectos en tarjetas sin efectos en el chip (portátiles): en vez de un aviso, muestra Smart Volume por software y bajar la música, dice si están actuando y permite abrir EasyEffects, que es quien los aplica.
- EasyEffects cerrado: si el ecualizador o Smart Volume lo necesitan, Atlas lo abre y avisa (se quita en Opciones).
- Si falta EasyEffects, sus complementos u otro programa que Atlas usa, avisa al iniciar sesión y la ventana ofrece instalarlos (`audio-profile deps install`, en Arch Linux).
- El atajo `b` del modo Audio de sway vuelve a encender esa función; antes solo la apagaba.
- La pregunta de los auriculares sale también cuando el escritorio no pasó la pantalla a los servicios de systemd; Atlas la busca, igual que para abrir EasyEffects. Si no se puede abrir, lo avisa en vez de callarse.
- Icono de la bandeja: el clic vuelve a abrir la ventana. Si el icono arrancaba antes que el escritorio no conocía la pantalla y fallaba en silencio; ahora la busca en cada clic y, si no puede abrirla, avisa. En swaybar, que no dibuja menús, el clic derecho también abre la ventana.
- `eq why` acepta también la URL de una emisora.
- `make deps-arch` y una línea de `pacman` en el README instalan todas las dependencias en Arch Linux.

### Volumen casi a cero (2026-12-27)
- `doctor` y `card-check` avisan si la salida está en mute o por debajo del 10 % (-60 dB, no se oye). Antes daban «sale señal» con la salida al 1 %.

### Seguridad (2026-12-27)
- `settings import` ya no acepta enlaces ni archivos especiales. Con dos archivos preparados a mala idea, el primero podía dejar un enlace en tu configuración y el segundo escribir a través de él fuera de ella (por ejemplo en `~/.bashrc`). Al exportar, los enlaces se guardan como el archivo al que apuntan.
- `settings import` nunca cambia la clave del control desde el móvil, y se admiten nombres de archivo con «:».
- Control desde el móvil: 16 conexiones a la vez como máximo y 10 s para hablar; antes cualquiera de la red podía abrir miles sin la clave. Las órdenes con datos de otro tipo se rechazan sin error interno.
- Los títulos de canciones, ventanas y programas se limpian de secuencias de terminal antes de mostrarse.
- El aviso de avería de la ventana muestra bien los textos con «&» o «<».
- El ejecutable se compila con más protecciones (pila y tablas de enlace) y ya no usa `popen()`.

### Limpieza interna (2026-12-27)
- Sin cambios de comportamiento: fuera el código sin uso de la v0.1, las funciones largas en C partidas y la ventana repartida en un módulo por página.
- `make test` y el lint tardan unos 10 s y 5 s (antes, cerca de un minuto cada uno).

### Más cambios
- Inglés: Atlas entero (ventana, bandeja, página del móvil, mensajes de `audio-profile` y nombres de los perfiles) en español o inglés. `audio-profile lang es|en|auto` o Opciones → Idioma; por defecto, español. Las traducciones están en `i18n/en.json` y `make test` falla si falta alguna (`scripts/i18n.py check`).
- Smart Volume en cualquier tarjeta (`audio-profile smartvol`, página Opciones, doctor): nivelador de la mezcla completa que sube lo flojo y baja lo fuerte, como el de la Sound Blaster Z. Si la tarjeta lo trae, actúa su chip; si no, Atlas lo hace por software en EasyEffects. Modos Normal (con nivel 0–100), Fuerte y Noche; en los juegos se pausa.
- Los cambios de volumen de vídeos y llamadas ya no van de golpe: la música baja en 0,6 s y vuelve de forma gradual en 2,5 s. Si mueves el volumen a mano a mitad, se queda donde lo dejes.
- Bajar volumen en vídeos y llamadas: el nivel («Baja al 30 %») es ahora el % de lo que se oye; antes se aplicaba sobre la escala cúbica de pactl y el 30 % eran -31 dB, casi silencio. Ahora son -10,5 dB y se sigue escuchando.
- Doctor: las capturas pasivas (visualizadores, medidores, el detector de voz de Atlas) ya no dan el aviso falso de «sin tiempo real».

### Bajar volumen solo cuando alguien habla (2026-12-22)
- Con una llamada abierta pero nadie hablando (Meet en silencio), la música y los juegos suenan
  normal. Un detector de voz escucha lo que suena de la llamada (pw-record a 8 kHz mono, solo
  mientras hay llamada y algo que bajar): baja al haber sonido seguido (200 ms) y devuelve el
  volumen tras 4 s de silencio. Sin pw-record, se baja durante toda la llamada, como antes.
- Si cambias tú el volumen de la música o del juego durante la llamada, Atlas ya no lo toca hasta
  que termine.
- Al cerrar o reiniciar el daemon, lo que estaba bajado vuelve a su volumen (SIGTERM/SIGINT).

### Tiempo real y micrófono en el doctor (2026-12-22)
- `doctor` mira los programas que usan el audio ahora (lo que suena, lo que graba del micrófono,
  EasyEffects y PipeWire) y avisa si alguno procesa el audio SIN tiempo real: con el equipo cargado
  se entrecorta la música y la voz en las llamadas. Dice cómo activarlo según la causa (configuración
  vieja de PipeWire sin `module-rt`, usuario sin permisos de tiempo real, reiniciar el programa).
- El daemon avisa con una notificación, una vez por programa, si algo suena sin tiempo real.
- Avisa de `client.conf`, `client-rt.conf`, `pipewire.conf`, `pipewire-pulse.conf` o `jack.conf`
  completos (en /etc o en tu carpeta) que no cargan el módulo de tiempo real.
- Micrófono: preset de entrada de EasyEffects que borra la voz (DeepFilterNet con límite > 30 dB,
  puerta con umbral alto y reducción fuerte), micrófono con la ganancia ≥ 90 % (satura) y
  DeepFilterNet que no da abasto (avisos «Underrun detected» del EasyEffects abierto ahora).
- Nace del caso del 22-12-2026 (ver docs/CONTINUIDAD.md).

### Llamadas, ports nativos y consolas modernas (2026-12-22)
- Bajar volumen (`duck`): durante una llamada bajan también los juegos (`duck games on|off`), no
  solo MPD. Las llamadas del navegador (WhatsApp Web, Meet...) se detectan porque graba del
  micrófono (`duck.mic_apps`); el daemon reacciona al instante (eventos de source-output). La voz
  de la llamada nunca se baja. Si el juego se cierra mientras está bajado, se le devuelve el
  volumen al volver a abrirse (WirePlumber recordaba el 30 %).
- Streams nativos de PipeWire (SDL): el programa y el pid se toman del cliente cuando el stream
  no los dice. El port de Super Metroid (`sm-nshvc`) pasa de «gaming» genérico a `retro` con
  ecualizador de 16 bits.
- Consolas de 32 bits en adelante (PlayStation 1-3, PSP, Xbox, 360, N64, GameCube/Wii, Wii U,
  Switch, DS/3DS, Dreamcast, Saturn) van al perfil `gaming` aunque se abran con RetroArch:
  condición nueva `era=modern|retro` en auto.rules, «-» en retro.map = consola moderna.
- Ports nativos: Need for Speed: Most Wanted (`nfsmw-linux`) → `racing`; Zelda: Breath of the
  Wild (`savagewind`) → `adventure`; SPC Deck (`spcdeck-gui`, música .spc de SNES) → `retro`.

### Auriculares: preset para la Razer BlackShark V2 X y genéricos (2026-12-19)
- Correcciones incluidas, sin internet: `eq headphones presets`. Razer BlackShark V2 X (promedio
  de las mediciones de crinacle y Rtings en AutoEq) y dos genéricas, de diadema e in-ear (la mitad
  de la corrección mediana de 80 modelos medidos). También con un clic en Ecualizador.
- Con auriculares, la base de EasyEffects es otra: `eq.headphones_base` (de fábrica
  `Atlas_Auriculares`, plana y con limitador). Antes se usaba la de los altavoces, con sus graves
  y medios reforzados.
- Variantes `.hp` de los perfiles: X-Bass apagado y ecualizador de la tarjeta casi plano; se
  mantienen el surround virtual y un refuerzo moderado en los juegos.
- «5.1 directo» solo actúa con altavoces: con auriculares, los juegos y el vídeo pasan por
  EasyEffects y reciben la corrección. Al volver a los altavoces se repone la lista completa.

### Salida y perfil activo a la vista (2026-12-19)
- Selector Altavoces | Auriculares en la barra superior, junto a Automático | Manual: visible en
  todas las páginas. Sigue también los cambios hechos desde la bandeja o al enchufar el jack, y
  vuelve a la salida real si el cambio falla. Sustituye a la insignia «Auriculares».
- La página Perfiles empieza con el perfil activo destacado.

### Tarjeta muda al volver de la VM (2026-12-13)
- `card-check`: mide si sale sonido de verdad con la captura What U Hear de la tarjeta. Si hay
  silencio, prueba con un tono de −70 dBFS. Distingue «chip mudo» de «no suena nada» y de
  «volumen a 0». El doctor lo usa en vez de la antigua línea «Audibilidad: no medible».
- `card-reset`: para el audio, reinicia la tarjeta con pkexec (soltar driver, reset de bus PCI,
  recargar driver y firmware del DSP) y lo vuelve a arrancar. El ayudante root
  (`sudo make install-root`) solo acepta dispositivos de audio HDA.
- El daemon, cuando la tarjeta desaparece (passthrough) y vuelve, lanza `card-check --auto`
  en otro proceso. Si el chip está mudo, avisa y abre una terminal con `card-reset` para
  que pongas la contraseña (no hace falta agente gráfico de polkit). Opción
  `card.auto_check`.
- Motivo: el 13-12 la Sound Blaster volvió de la VM con el DSP «running» y hw_ptr avanzando,
  pero sacando silencio digital; doctor y recover decían que todo estaba bien.

### Mezcla a 5 altavoces estilo Pro Logic II (2026-12-12)
- `upmix`: el central lleva lo común a los dos canales y se resta de los frontales; los
  traseros llevan el ambiente (decodificador pasivo de Pro Logic II, desfase de 90°, sin
  agudos altos y con retraso).
- `upmix mode suave|fiesta`, también en Opciones y en el menú de la bandeja.
- Corregido: una salida del filtro que además alimentaba a otro nodo dejaba todo en silencio.

### Juegos con más pegada (2026-12-12)
- Los perfiles de juegos (fps, racing, adventure, gaming, retro) apagan Smart Volume: es un
  compresor y aplanaba el motor y las explosiones. Al salir del juego vuelve el de tu base, y
  el daemon ya no lo vuelve a encender mientras dura el perfil (respeta lo que fija el perfil).
- «Juegos» recupera +2 dB en 31 Hz.
- «5.1 directo» incluye los juegos de Wine/Proton. Como PipeWire no anuncia su binario a
  EasyEffects, Atlas añade el nombre del stream de cada juego nuevo a la lista de excluidos
  (`surround learn`, lo hace el daemon cada 10 s) y lo pasa a la tarjeta con sus 6 canales.

### EasyEffects sin bloqueos, 5.1 de verdad, asistente de altavoces y más (2026-12-12)
- `audio-profile ee`: EasyEffects como servicio (`atlas-easyeffects.service`) con
  `QSG_RENDER_LOOP=basic`, que evita su bloqueo en Wayland; arranque al iniciar sesión,
  reinicio y vigilancia: el daemon lo reinicia solo si deja de responder.
- `audio-profile upmix`: música en los 5 altavoces con un filtro de PipeWire
  (`atlas-upmix.service`); se aparta solo con auriculares.
- `audio-profile surround`: los reproductores de vídeo van directos a la tarjeta (5.1 real)
  sin pasar por EasyEffects.
- `audio-profile duck`: baja la música de MPD mientras suena un vídeo o una llamada.
- `audio-profile night`: perfil Noche por horario (los juegos conservan el suyo).
- `audio-profile speakers`: ruido rosa por altavoz, niveles respecto a los frontales
  (guardados en la base de volumen) y barrido de graves para el paso al subwoofer.
- `audio-profile eq crossfeed`: crossfeed para auriculares en los presets de Atlas.
- Icono en la bandeja (`audio-profile tray`: clic izquierdo abre la app, derecho el menú, rueda
  el volumen), atajos nuevos en el modo Audio de sway y control
  desde el móvil en la red local con clave (`audio-profile remote`).
- `audio-profile settings export|import`: tus ajustes y presets en un `.tar.gz`; al importar
  solo entran esas carpetas y antes se guarda lo de ahora.
- GUI: página Opciones, «Igualar niveles» en Altavoces y el preset que suena en Inicio.
- doctor: los arreglos de EasyEffects usan `audio-profile ee`.

### Corrección de sala y auriculares, comparar y nombre real de la tarjeta (2026-12-12)
- `audio-profile eq room`: cortes en las notas graves que retumban en tu habitación. En la
  GUI, Altavoces → Prueba de sala: 7 notas (40–160 Hz) que marcas de oído, sin micrófono.
- `audio-profile eq balance` y prueba de centrado (izquierda, centro, derecha, centro).
- `audio-profile eq headphones search|set|off`: corrección de auriculares con mediciones de
  AutoEq hacia la curva Harman; varias mediciones del mismo modelo se promedian. Búsqueda
  tolerante a erratas y espacios («hd600», «sennhieser hd 600»).
- La corrección se suma a todos los presets `Atlas_*` y a `Atlas_Corregido` (tu base
  corregida). Solo vale la del modo de salida actual; al cambiar entre altavoces y
  auriculares los presets se rehacen solos.
- Las bandas del ecualizador se solapan: copiar la curva banda a banda daba cortes más
  hondos y anchos de lo pedido (-4 dB salían -4.8, y -4.2 a un tercio de octava en vez de
  -2.4). Ahora se ajustan por mínimos cuadrados: error medio 0.15 dB con auriculares.
- `audio-profile eq compare on|off` y botón «Mantén para oír tu base» en la GUI: comparación
  al mismo volumen.
- `doctor`: aviso de graves reforzados dos veces (X-Bass + Bass Loudness/Enhancer) y de
  EasyEffects bloqueado (el socket acepta, pero no contesta).
- Nombre real de la tarjeta en la GUI y en `devices` (p. ej. «Creative Sound Blaster Z» en vez
  de «CA0132 Sound Core3D [...]»): primero la Hardware DB; si no, el códec del driver cuando
  el nombre PCI vale para varios modelos; si no, como antes.
- Nuevo módulo `atlas_tune.c` con sus pruebas (`tests/test_tune.c`).

### Ajustes de fábrica para Sound Blaster Z + Logitech X-530 (2026-12-12)
- `base.conf` de fábrica con gestión de graves: satélites (2") como no full-range y
  redirección al subwoofer por debajo de 120 Hz. Sin esto la música estéreo no llegaba al
  subwoofer (EasyEffects solo envía FL/FR).
- Escala del crossover corregida: el driver usa valor v = (v+1) × 10 Hz (el «80 Hz» de
  antes era 90). El driver reutiliza el crossover de X-Bass para la redirección al cambiar
  de salida o al reanudar: los dos llevan siempre el mismo valor y el de X-Bass pasa a ser
  parte de los altavoces.
- Perfiles de altavoces sin X-Bass (el driver lo apaga en 5.1) y sin refuerzo a 31 Hz (el
  subwoofer de 5,25" no llega); las curvas por género tampoco suben por debajo de 40 Hz.
- Smart Volume ya no es de ningún perfil: va con tu volumen (`volumes.conf`). Antes el
  perfil `music` lo apagaba y, con un sistema que dependía de él, la música bajaba ~25 dB
  (medido con la captura «What U Hear» de la tarjeta).
- Tus cambios sobre un perfil se guardan aparte (`tweaks.conf` / `tweaks.hp.conf`) y
  `audio-profile dsp reset` (o «Restablecer ajustes de fábrica» en Efectos) los borra.
- `doctor`: «Graves al subwoofer» (frontales full-range, redirección apagada, crossover
  fuera de 80–150 Hz o distinto del de X-Bass); el aviso de graves dobles solo cuenta X-Bass
  cuando actúa (auriculares o 2.0/4.0).
- GUI: crossover en Hz correctos; el deslizador mueve los dos crossovers.

### Interfaz renovada (2026-12-07)
- Solo la parte gráfica de Atlas Audio; la lógica no cambia.
- 14 iconos simbólicos propios (servicios, conexión, hardware, acústica, latencia,
  protección, perfiles, efectos, mezclador, recuperación, diagnóstico y estados) y 7 a
  color para dispositivos (tarjeta, altavoces, micrófono, webcam, pantalla, auriculares y
  programa genérico).
- Inicio: cada nivel de salud con su icono y color de estado; portada que cambia a verde o
  rojo; tarjetas de reloj, perfil y protección con insignia; perfiles rápidos en chips.
- Barra de título: selector Automático/Manual con iconos, insignias de perfil y de estado
  («Audio correcto», «Con avisos», «Sin audio»), dispositivo en un chip y logo reparado
  (las ondas no se veían).
- Perfil activo en verde en la tarjeta, la barra de título, Inicio y perfiles rápidos.
- Mezclador y «Modo de perfiles»: icono real de cada programa (tema o `.desktop`, en
  caché) y de cada dispositivo; los virtuales usan el de su programa (EasyEffects,
  Zebamp…).
- Iconos en la barra lateral, cabeceras, secciones, efectos y botones; capturas al día.

### Ecualizador según lo que suena (2026-12-06)
- `audio-profile eq`: Atlas reconoce la familia de lo que suena y carga en EasyEffects el
  preset que le toca (salsa, tropical, urbano, rock, pop, electrónica, retro 8 y 16 bits).
  Diseño: `docs/RFC-ecualizador-genero.md`.
- Presets generados desde tu preset base (`eq.base_preset`, por defecto `Musica`): mismos
  efectos, solo cambian las ganancias del ecualizador (cambio sin corte) y la salida
  compensa el volumen percibido (filtros RBJ, ruido rosa y ponderación A).
- MPD: ruta → etiqueta → artista → carpeta → internet. Avisos por `idle` (sin sondeo);
  votaciones en memoria. Internet (MusicBrainz, luego iTunes) en un proceso aparte, con
  caché: `audio-profile genre-lookup <artista>`. Etiquetas y nombres basura no cortan la
  cadena ni se buscan.
- Retro: núcleo de RetroArch (`/proc/<pid>/maps`), binario del emulador y extensión del
  juego (`rules/retro.map`).
- Requisito: EasyEffects. `eq status`, `eq install` y `doctor` avisan si falta o está
  cerrado. Preset base de fábrica `Atlas_Base` (plano, 32 bandas) para equipos sin el tuyo.
- Géneros: «Salsa y tropical» (iTunes) → tropical; «Mambo de calle» → urbano; empate
  salsa/merengue en MusicBrainz → tropical. MusicBrainz ocupado (503): hasta 2 reintentos
  y nunca se guarda un «no encontrado» falso.
- `atlas_conf_set` en C (mismo formato que la GUI): `eq on|off|base|online` lo usan.
- Medido en la biblioteca real (300 canciones al azar): 96 % con familia sin internet.
  CPU del daemon sin cambios (≈ 0,4 %, dentro del ruido), memoria 5,5 MB.

### Mantenimiento (2026-11-09)
- El detector de tarjetas ya no llena el journal con «/proc/asound/cardN/codec#M supera
  2048 bytes»: lee solo la primera línea (`Codec:`), que es lo único que necesita.
- Makefile: `make CFLAGS=...` ya no pierde los includes ni las librerías, y cada objeto
  depende solo de las cabeceras que incluye (`-MMD`); antes cualquier cabecera recompilaba
  todo.
- `dsp save` comprueba la reserva de memoria.
- CI en GitHub Actions (Debian 13): compilación con `-Werror`, `make test`,
  `make test-asan` y `make lint` en cada push.

### Revisión de buenas prácticas (2026-11-08)
- **Seguridad**: `ppm_exec` ya no usa `system()`. Volumen, mute, salida por defecto y
  `move` ejecutan sin shell; un valor de perfil o un nombre de nodo con `;`, comillas o
  `$(...)` ya no puede ejecutar comandos. El volumen se valida (0-150).
- **Daemon**: la consulta de géneros de Steam ya no bloquea el bucle (hasta ~20 s, con
  riesgo de no proteger el audio si se suspendía en ese momento): va en un proceso aparte.
- **Daemon**: `pactl subscribe` avisa de qué suena; la comprobación periódica pasa de 2 s
  a 6 s. CPU medida con 3 streams: 0,38 % → 0,19 %. (La cifra anterior de 0,07 % se midió
  con el automático en pausa y no era representativa.)
- `backup` guardaba `~/.config/audio-profiles` (carpeta de la v0.1): ahora guarda la
  configuración real, `asound.state` y el estado de las tarjetas, sin shell.
- Steam: nombre sin inicializar si solo respondía la tienda; JSON de `steam-genre` y de
  `--version` con json-glib (antes a mano, se rompía con comillas).
- GUI: `NameError` al fallar la recuperación (`e` usada tras el `except`).
- `atlas_run`: `/dev/null` comprobado, grupo de procesos fijado también en el padre,
  sin devolver salida cortada si falta memoria. `atlas_read_file` reserva solo lo que
  ocupa el archivo y avisa si lo corta.
- Funciones de registro con formato comprobado por el compilador; API de procesos
  `const` correcta; mensajes de la capa v0.1 en español.
- Limpieza: 100 archivos muertos u obsoletos fuera del repositorio (copias `.bak`,
  informes, código que no se compilaba, scripts viejos). Documentos de la v0.1 movidos a
  `docs/historico/`.
- Nuevos: `docs/ARQUITECTURA.md`, `docs/DESARROLLO.md`, `make test-asan`, `make lint`.


### Tu audio base manda siempre
- La base es tu `~/.config/asound.state` completo: altavoces, volúmenes **con Master**
  (`base.include_master=yes` por defecto) y tus efectos/EQ («Mi sonido»).
- `profiles.effects=personal` (por defecto): los perfiles solo cambian rate/quantum y
  conservan tus efectos. `profiles.effects=profile` vuelve a los efectos de cada perfil.
- El daemon comprueba la tarjeta cada `base.enforce_seconds` (10) y restaura lo que se
  desvíe de tu base (`base.enforce`). Un control que el driver no mantiene se deja tras
  3 intentos. Ya no hace falta `alsactl --file ~/.config/asound.state restore`.
- `dsp set` (y la GUI) con efectos personales guarda el cambio en `personal.conf`, para
  que el daemon no lo revierta. `dsp apply <preset>` aplica exactamente ese preset.
- El daemon relee `atlas.conf` cuando cambia: los ajustes de la GUI llegan sin reiniciarlo.

### Modo automático / manual
- Elegir un perfil a mano ya no pausa el automático para siempre: se recuerda qué habría
  elegido Atlas en ese momento (`lock_winner`) y el automático vuelve solo cuando eso
  cambia (otra aplicación o un juego). `auto off` = modo manual permanente.
- GUI: selector **Automático | Manual** en la cabecera y en Perfiles, con el estado
  «Automático · en pausa». La cabecera lee `auto.json` (sin lanzar la CLI).
- Detección: streams nativos de PipeWire (mpv…) sin `application.process.binary` usan
  `application.id`; antes la regla `binary=mpv` nunca se cumplía.

### Consumo
- El daemon escucha los eventos del mezclador ALSA (jack y base) en vez de sondear con
  amixer; el sondeo queda como red de seguridad (30 s / 5 min). CPU medida en reposo con
  audio sonando: 0,54 % → 0,07 % de un núcleo (medido con el automático en pausa; ver
  la revisión de buenas prácticas). Corrección de la base en ~2,5 s.
- Tarjeta destino de la vigilancia en caché (5 min): sin 6 llamadas a pactl por revisión.
- Perfiles automáticos: sin streams no se consulta a sway ni a MPRIS.
- Servicio con `Nice=10`, E/S idle y límite de memoria (48/96 MB).
- GUI: no consulta el estado mientras la ventana no tiene el foco.

## 0.2.0 — 2026-11-03

### BUG-001 (audio perdido tras suspender)
- Sonda funcional `hw_ptr`, pasiva o con flujo de silencio. Detecta el DMA atascado
  que antes daba falso positivo en status y doctor.
- Salud por niveles: servicios, conexión, hardware y acústica (esta última se declara
  "no medible").
- `recover` reescrito como escalera verificada: reabrir tarjeta → pipewire-pulse →
  PipeWire completo + reparación del portal. Captura evidencia antes de actuar y
  restaura defaults, perfiles, volumen por canal y rate/quantum.
- Daemon `watch`: inhibidor delay de logind, cierra el PCM antes de S3, restaura y
  verifica al reanudar, y deja un historial por ciclo.
- `history`, `report`, `test-tone`, `check`.

### Detección y salida
- MPRIS: el título y la URL de lo que suena (pestañas en segundo plano) se asocian a su
  stream por PID o por programa. Condiciones `url~` y `title~` sobre MPRIS.
- Género automático de juegos de Steam (`genre=`): etiquetas votadas de SteamSpy, con la
  página de la tienda como segunda fuente y caché local. Comando `steam-genre`. Nueva suite
  `test_steam`.
- Modo auriculares (`output`): perfil de tarjeta estéreo, capa `headphones`, variantes `.hp`
  de los 13 presets y cambio automático por transición del jack. Tecla `h` en sway.
- `base hw-lock`: `api.alsa.soft-mixer` por tarjeta, para que PipeWire no reescriba el
  mezclador de hardware. Lo vigila doctor.
- Master excluido de la base por defecto (`base.include_master`): es el mando de volumen
  del usuario.

### Base de volumen
- `base import|save|show|apply`: el `asound.state` del usuario se convierte en capas
  `base` (altavoces), `volumes` (canales) y `personal` (perfil «Mi sonido»). Todos los
  perfiles se aplican sobre esa base. El daemon la aplica al iniciar sesión.
- El `base.conf` de fábrica queda mínimo. La gestión de graves a 120 Hz pasa a ser el
  preset opcional `x530-graves-al-sub`.
- `dsp save` ya no guarda controles de volumen ni de altavoces.
- Nueva suite `test_base` (parser de alsactl con el formato real).

### Perfiles y DSP
- 13 perfiles de fábrica (nuevos: `browsing`, `video`, `retro`, `fps`, `racing`, `adventure`) con
  presets DSP por hardware para Sound Blaster Z + Logitech X-530.
- `dsp get|set|apply|save|presets`. Preset opcional de graves a 120 Hz para X-530.
- Perfiles automáticos por ejecutable, juego de Steam o título de ventana (`auto ...`).
- Perfiles del usuario en `~/.config/audio-profile/profiles` (tienen prioridad).
- `alsa-save` guarda en la carpeta del usuario y nunca sobrescribe presets versionados.
  `apply` hace copia ALSA previa.

### Hardware DB (EPIC-04)
- Descubrimiento estable por sysfs, emparejamiento único/ninguno/ambiguo/parcial,
  registro sin duplicados, `--link` sin tocar archivos versionados, `hardware-validate`
  e integración en doctor.

### Seguridad y calidad
- Los comandos nuevos y los reescritos usan `fork/execvp` sin shell. Se eliminó la
  inyección en `hardware-info`, `save` y `load`.
- `status` interpreta bien `clock.force-*` (la "anomalía" de v0.1 era de formato).
- Orden de canales del volumen preservado (regresión cubierta en `test_auto`).
- 3 suites de pruebas nuevas: `test_probe`, `test_hwdb`, `test_auto`.

### GUI
- Atlas Audio (GTK4/libadwaita) con páginas Inicio, Perfiles, Efectos, Ecualizador,
  Altavoces (prueba por canal), Mezclador, Recuperación, Hardware y Diagnóstico.
