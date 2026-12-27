# Continuidad · Atlas 0.2 (2026-11-04)

Estado al pausar el trabajo. Rama `feature/atlas-0.2`, sin push ni merge.

## Hecho e instalado
- CLI `audio-profile` 0.2.0 y GUI `atlas-audio` en `~/.local` (`make install`, `make install-gui`).
  La v0.1 de `/usr/local` está borrada.
- `audio-profile-watch.service` (usuario) habilitado y activo: quiesce antes de S3,
  recover verificado al reanudar, perfiles automáticos, seguimiento del jack.
- Base de volumen importada de `~/.config/asound.state` → `~/.config/audio-profile/hardware/ca0132/dsp/{base,volumes,personal}.conf`.
- `base hw-lock on` activo (`~/.config/wireplumber/wireplumber.conf.d/60-atlas-hw-mixer-lock.conf`).
- Sway: `include ~/.local/share/audio-profile/sway/atlas-audio.conf` en `~/.config/i3/config`
  (`$mod+a` abre la app, `$mod+Shift+a` modo Audio con iconos).
- 11/11 suites de pruebas pasan (`make test`).

## 2026-11-04 (tarde)
- BUG-001 cerrado. El daemon relee `atlas.conf` en caliente.
- Base = asound.state completo (incl. Master y efectos), vigilada cada 10 s por el daemon.
  Los perfiles ya no pisan tus efectos (`profiles.effects=personal`).
- Copia de las capas anteriores: `~/.config/audio-profile/hardware/ca0132/dsp/backup-20261104-183952/`.
- Consumo: el daemon escucha eventos ALSA (sin sondeo con amixer) y `pactl subscribe`
  (qué suena). CPU real con streams presentes: ~0,19 % (el 0,07 % anterior se midió en pausa).
  Servicio con Nice=10 y E/S idle. La GUI no consulta nada sin foco.
- Modo Automático | Manual en la GUI (cabecera y Perfiles). Elegir un perfil a mano pausa el
  automático solo hasta que cambia lo que suena (`lock_winner` en auto.json).
- Detección de mpv (streams nativos de PipeWire) corregida vía `application.id`.
- Ojo al probar: `audio-profile apply X` pausa el automático; terminar con `audio-profile auto on`.

## 2026-11-08: revisión de buenas prácticas
- Inyección de comandos corregida (capa ppm_*, sin shell), Steam fuera del bucle del
  daemon, `backup` arreglado, 100 archivos muertos fuera, docs v0.1 a `docs/historico/`.
- Antes de cada commit: `make test && make test-asan && make lint` (ver docs/DESARROLLO.md).

## 2026-12-06: ecualizador según lo que suena
- Instalado y activo (`eq.enabled=yes`, base `Musica`); 8 presets `Atlas_*` en
  `~/.local/share/easyeffects/output/`. Probado en vivo: cambio de canción en MPD →
  preset al instante (Pete Tong → Atlas_Electronica, salsa → Atlas_Salsa).
- Arreglado de paso un fallo del cliente MPD (búfer sin terminar tras `realloc`: tomaba
  restos de memoria por el saludo); prueba de regresión en `test_mpd`.
- Falta: probarlo con un juego retro de verdad (cubierto por pruebas, no en vivo);
  la GUI aún no muestra la familia (`audio-profile eq status`).

## 2026-12-12: 11 funciones nuevas, mezcla Pro Logic II y juegos
- Subido a main: ajustes de fábrica SBZ + X-530 (8ce0482) y 11 funciones (a548334): `ee`
  (servicio con QSG_RENDER_LOOP=basic, vigilancia), `upmix`, `surround`, `duck`, `night`,
  `speakers`, `eq crossfeed`, bandeja (SNI propio: Ayatana no atiende el clic izquierdo),
  `remote`, `settings export|import`, página Opciones en la GUI.
- **Sin commit** (instalado y probado):
  - `upmix` estilo Pro Logic II: central = lo común a L y R (restado de los frontales),
    traseros = decodificador pasivo PLII (hilbert 90°, paso bajo, retraso); modos
    `upmix mode suave|fiesta` (enlace `%S/audio-profile/upmix.conf`), selector en Opciones
    y en la bandeja. Medido con un null-sink propio: suave deja la voz 19 dB más baja atrás.
    Lección: en filter-chain una salida del grafo que además alimenta a otro nodo deja todo
    en silencio (el central sale por un `copy` aparte).
  - Juegos: los perfiles de juegos apagan Smart Volume (es un compresor; aplanaba el motor
    de ATS) y `base enforce` respeta lo que fija el perfil activo; «Juegos» +2 dB en 31 Hz.
  - «5.1 directo» incluye Wine/Proton. PipeWire no anuncia el binario de los clientes de
    pipewire-pulse a EasyEffects (solo `node.name`), así que `surround learn` (el daemon,
    cada 10 s, en otro proceso) añade el nombre del stream a la lista de excluidos y lo mueve
    a la tarjeta. ATS y ETS2 ya van directos con 6 canales. Valores de atlas.conf hasta 1024.
- Estado en vivo: surround ON, upmix OFF (modo suave), duck/night/remote OFF, bandeja ON.
- Avisos inocuos: lilv «duplicate version» de los Zam (están en /usr/lib/lv2 y en
  /mnt/disco16t/plugins_audio/lv2); un «link failed» de WirePlumber al reiniciar EasyEffects.
- Falta: que el usuario confirme cómo suena el motor en ATS/ETS2 y pruebe `upmix` (suave y
  fiesta); decidir commit/push; capturas de docs sin la página Opciones; quizá igualar el
  volumen de los juegos ahora que no pasan por EasyEffects.

## 2026-12-13: la tarjeta volvió muda de la VM → `card-check` / `card-reset`
- Síntoma: «EasyEffects no suena». No era EasyEffects: la máquina virtual (passthrough de la SBZ,
  0000:27:00.0) se apagó a las 15:34 y la tarjeta volvió a Linux como **card 1** (la HDMI de
  la NVIDIA quedó como 0) con el DSP «running» y hw_ptr avanzando, pero **silencio digital**.
  `doctor` y `recover` decían OK. La radio de MPD además estaba colgada (URL con 302).
- Medir: los monitores de PipeWire (`parec -d X.monitor`) dan siempre −inf en este equipo;
  lo fiable es la captura **What U Hear** (`hw:<card>,2`): −inf con el chip mudo, −16 dBFS sano.
- No llegó a D3cold con `power/control=auto`. Lo arregló: unbind `snd_hda_intel` → `echo 1 >
  /sys/bus/pci/devices/0000:27:00.0/reset` (bus) → bind. La escritura del DSP del perfil
  `music` NO tiene la culpa (se reaplicó tras el reset y siguió sonando).
- Hecho (**sin commit**): módulo `atlas_silence` (+ `tests/test_silence.c`, 38 asserts),
  `card-check [--json] [--auto]`, `card-reset [--yes]`, doctor «Sonido real en la salida»,
  daemon: al volver la tarjeta lanza `card-check --auto` (abre kitty con `card-reset` si está
  muda; enfriamiento de 10 min), ayudante root `data/root/atlas-card-reset` + polkit
  `org.atlas.card-reset` (`sudo make install-root`), opción `card.auto_check`.
  - El usuario eligió «Atlas pide contraseña» (pkexec) y NO arrancar agente de polkit (miedo
    a perder la sesión de Brave): pkexec pregunta en la terminal que abre Atlas.
  - CA0132: `snd_pcm_set_params()` hace que la captura dé EIO; hay que usar hw_params a mano.
  - Tono de prueba: −70 dBFS (Smart Volume lo sube ~28 dB: a −50 dBFS se oía).
- Medido: make test/test-asan/lint limpios (19 suites). CPU del daemon 0,48 % en reposo
  (la referencia de noviembre era 0,19 %; el cambio no añade temporizadores: sospecha de
  `surround learn` cada 10 s, sin comprobar).
- Visto de paso: la sonda hw_ptr marcó ✓ con «avanza 0 frames en 400 ms» (revisar).
- `sudo make install-root` HECHO (16:07; validaciones del ayudante probadas). Falta probar `card-reset` con pkexec de punta a punta;
  commit/push de esto y de lo del 12-12.

## 2026-12-22: llamadas de WhatsApp, port de Super Metroid y consolas modernas
- Problema: jugando al port de Super Metroid (`sm-nshvc`, SDL con PipeWire nativo) y hablando por
  WhatsApp Web en Brave, el juego no bajaba. Causas: `duck` apagado y solo para MPD; el stream del
  port no trae binario ni pid (están en el cliente), así que caía en `gaming role=game`.
- Hecho: `duck` baja juegos en llamadas; llamada del navegador = captura de micrófono de un programa
  de `duck.mic_apps`; consulta de clientes (`pactl list clients`) solo si falta el binario;
  `era=modern` para RetroArch con núcleos de PS1/PS2/PS3/Xbox/360/N64/GC...; `bin sm-nshvc retro16`.
- Probado en vivo: Super Metroid → retro + Atlas_Retro_16bit; llamada simulada (pw-record como
  «brave») → juego 100 % → 30 % → 100 %. `duck` ACTIVADO en la config del usuario.
- Sin probar en vivo: un núcleo moderno real en RetroArch (cubierto por pruebas del mapa).
- Después: nfsmw-linux → racing, savagewind → adventure, spcdeck-gui → retro (probado en vivo).
- SIN COMMIT (junto con lo de auriculares del 19-12).

## 2026-12-22 (tarde): audio cortado con la CPU cargada y micrófono entrecortado en llamadas
Hecho fuera del repo (configuración del sistema y de EasyEffects), en una sesión abierta en otra carpeta.
- **Causa 1, audio cortado con la CPU saturada:** `/etc/pipewire/client.conf` y `client-rt.conf` eran
  de 2021 y no cargaban `libpipewire-module-rt`. EasyEffects y mpd procesaban el audio con prioridad
  normal (`TS`). Se movieron a `/etc/pipewire/viejo-2021/`. Ahora EasyEffects va en `FF` 83 y mpd en `FF` 40.
  Prueba: 24 bucles de carga → 0 cortes nuevos en `pw-top` (antes `easyeffects_sink` tenía 219).
- **Causa 2, micrófono entrecortado en WhatsApp (solo con EasyEffects):** el preset de entrada
  `Voz_Limpia_C920` borraba el **43 %** de la voz (las partes más suaves, alrededor de -41 dBFS).
  Cambios: DeepFilterNet `attenuation-limit` 60 → 20; gate `curve-threshold` -50 → -60 (el mínimo
  que acepta EasyEffects); `reduction` -12 → -6. Con eso, la voz perdida bajó a **0 %**.
  Copia: `~/.local/share/easyeffects/input/Voz_Limpia_C920.json.bak-2026-12-22`.
- **Ganancia del C920:** el volumen de PipeWire de la fuente mueve la ganancia analógica (`amixer`
  numid=3). Al 100 % el conversor saturaba, así que quedó en **63 %** (-12 dB, hardware 35/60;
  antes 53 % / 27). Ojo: `pactl set-source-volume X -8dB` es RELATIVO; usar % para un valor absoluto.
- **DeepFilterNet a veces se queda atrás** (`Underrun detected (RTF: …)`): 13 veces en la semana,
  con picos de RTF 6,55. Si siguen los cortes ocasionales, apagarlo y dejar que WebRTC suprima el ruido.
- **Cómo grabar el micrófono crudo:** WirePlumber redirige `pw-record --target <C920>` a
  `easyeffects_source`. Usar
  `pw-record -P '{ target.object="alsa_input.usb-046d_HD_Pro_Webcam_C920_<serie>-02.analog-stereo" node.dont-move=true node.dont-reconnect=true }'`.
- Falta: confirmar con una llamada real; probar la ganancia de 63 % con voz.
- **Integrado en Atlas (misma noche):** módulo `atlas_rt.c`. `doctor` tiene las secciones
  [tiempo real] y [micrófono] (programas sin SCHED_FIFO/RR, configuraciones sin `module-rt`, preset
  que borra la voz, ganancia ≥ 90 %, underruns de DeepFilterNet del proceso actual) y el daemon
  notifica una vez por programa. Probado en vivo: `pw-play` con el `client.conf` de 2021 → aviso en
  doctor y notificación; el preset `.bak` de antes del arreglo → aviso con los dos problemas.
  20/20 pruebas (nueva `test_rt`), ASan y lint limpios. SIN COMMIT.

## 2026-12-22 (noche): bajar volumen solo cuando alguien habla
- Problema: con Meet abierto y nadie hablando, la música seguía al 30 % (la llamada se detecta por
  el micrófono abierto). Ahora decide un detector de voz sobre la salida de la llamada
  (`pw-record --target <sink-input> --raw` 8 kHz mono, `node.dont-fallback` para no escuchar el
  micrófono si el stream desaparece). Umbral -50 dBFS (Meet en silencio ≈ -88), 2 bloques de 100 ms
  para bajar, 4 s de silencio para volver (con 2,5 s subía y bajaba entre frases).
- Volumen cambiado a mano durante la llamada = se respeta. Al cerrar el daemon se devuelve todo
  (antes moría con SIGTERM y dejaba la música al 30 %).
- Probado en vivo con Meet real (voz real de la llamada) y con voz simulada a un null-sink:
  baja/devuelve, respeta 60 % puesto a mano, reinicio con música bajada → 100 %.

## 2026-12-23: aviso de tiempo real falso con capturas pasivas
- El doctor avisaba «pw-cat sin tiempo real» por el visualizador de Zebamp (`pw-record`, node.passive).
  Reiniciarlo no servía: pw-record es de un solo hilo y nunca recibe tiempo real (comprobado con uno nuevo).
- Las capturas con `node.passive=true` (visualizadores, medidores, el detector de voz de Atlas) ya no se
  revisan: si se retrasan no cortan lo que suena ni lo que oye la otra persona. Doctor: ✓. Instalado, sin commit.

## 2026-12-23: la música bajaba casi a silencio con vídeos y llamadas
- Causa: `atlas_duck_volume` multiplicaba el % de pactl, que es cúbico: «30 %» = -31 dB.
- Ahora `duck.level` es el % de lo que se oye (amplitud): pactl = original × ∛(nivel/100). 30 % → 67 % de
  pactl = -10,5 dB. Silencio total lo decide el usuario con el volumen del propio programa (decisión suya).
- Probado: llamada simulada en un null-sink, MPD 100 % → 67 % → 100 %. 20/20, ASan, lint. Instalado, sin commit.

## 2026-12-23: bajar y devolver el volumen de forma suave
- Pedido del usuario: nada de golpe si suena una canción. Motor de fundidos en atlas_auto.c
  (`fade_start`/`atlas_duck_fade_step`, curva smoothstep): baja en 600 ms, vuelve en 2500 ms; el daemon da
  pasos cada 80 ms con un g_timeout propio (`fade_sync`), solo mientras haya alguno a medias.
- Cambio a mano detectado aunque esté a medias (`fade_passed`: lo leído debe estar en el tramo ya recorrido,
  ±1); si vuelve a bajar mientras subía, guarda el volumen al que volvía; al cerrar el daemon, directo.
- Probado: 100→67 en ~0,5 s, 67→100 en ~2,5 s a pasos de 1–2 %; mover a 50 % a media subida se respeta.

## 2026-12-23: Smart Volume en cualquier tarjeta
- Pedido: lo de la SBZ (la música queda debajo de un vídeo pero se oye) en cualquier tarjeta. El driver
  `ca0132.c` no tiene «SmartAudio» ni bajada por programa: es Smart Volume, un nivelador del DSP sobre la
  mezcla (el driver solo pasa switch, nivel 0–100 y modo Normal/Loud/Night). Diseño aprobado en
  `docs/superpowers/specs/2026-12-23-smart-volume-software-design.md` (enfoque A, dentro de EasyEffects).
- `atlas_smartvol.c`: motor según la salida actual (chip si la tarjeta tiene el control, si no software);
  etapas `compressor#90` (Boosting), `compressor#91` (Downward), `limiter#90` al final de los `Atlas_*`;
  el daemon ajusta en vivo con `set_property` (nombres kcfg en camelCase, enums por índice) tras cada carga.
  Curvas medidas con el LSP en un filter-chain aparte → null-sink (`scripts/medir-smartvol.py <dir> --generar` y luego con umbral/subida/relación):
  Normal 74: −70→−47, −20→−21, −3→−15 dBFS (+4 dB de compensación). Encendido por defecto.
- Ojo: EasyEffects guarda la base de datos de un plugin aunque ya no esté en la cadena: `get_property`
  no prueba que la etapa esté activa; mirar los nodos `ee_soe_*` en `pw-cli ls Node`.
- La base del ecualizador del usuario es su preset `Musica` (no se toca): con la base sola no hay nivelador
  por software (el doctor lo avisa). En la SBZ no cambia nada: actúa el chip.
- Probado en vivo: engine software → chip off, etapas activas en Atlas_Pop, modo noche al momento;
  engine auto → chip on (66, Normal) y `Musica` cargado otra vez. 21/21, ASan, lint. Instalado, sin commit.

## 2026-12-23: inglés
- Pedido: el inglés en Atlas «como en los demás» (Zebamp, SPC Deck): texto en español en el código,
  catálogo JSON, ajuste es/en/auto, español por defecto, prueba que falla si falta una traducción.
- C: `atlas_i18n.c` (`_()`, `N_()`, `atlas_lang_pick` pura y probada en `tests/test_i18n.c`), comando
  `lang`, `ui.language=es`, `ATLAS_LANG` para una orden. ~880 frases marcadas (las secciones del doctor
  siguen siendo ids en español en el JSON; solo se traducen en la salida de texto).
- Ventana: `gui/atlasaudio/i18n.py` (pregunta idioma y catálogo a `audio-profile lang status --json` y se
  fija en el lanzador antes de importar las ventanas), `tr()` en app/tray/widgets/remote/backend, la
  página del móvil se traduce al servirla (`PAGE_TEXTS`), Opciones → Idioma con «Reabrir ahora».
- Nombres y descripciones de los perfiles de fábrica: se traducen al cargarlos (`profile.c`).
- `i18n/en.json`: ~1270 frases. `scripts/i18n.py check` va en `make test` (23/23), ASan y lint limpios.
- Probado: ventana en inglés (Inicio, Opciones), `audio-profile list/doctor/smartvol/duck` en inglés y
  español por defecto intacto.

## Pendiente
1. ~~Cerrar BUG-001~~ — cerrado el 2026-11-04 (ver `docs/BUG-001.md`).
2. Probar auriculares enchufando de verdad (el jack de la SBZ siempre marca "on";
   el cambio automático solo reacciona a transiciones). Ahora va por eventos ALSA.
5. Reabrir la GUI para ver el selector Automático | Manual (la abierta era la versión vieja).
3. Opcional: `sudo pacman -S --asdeps libltc` para los plugins x42 en `/mnt/disco16t/plugins_audio`.
4. Decidir push/merge de `feature/atlas-0.2`.

## 2026-12-27: revisión de seguridad y buenas prácticas
Corregido (detalle en CHANGELOG): enlaces en `settings import` (permitían escribir en `~/.bashrc`), clave del móvil
importable, conexiones sin límite en `remote`, secuencias de terminal en títulos y el último `popen()`. Pruebas de
ataque en `tests/test_import.py` y `tests/test_remote.py`.
Limpieza: fuera el código sin uso de la v0.1 (`core/ppm_*`, `ppm_vector`, `ppm_string`...), funciones largas en C
partidas y `app.py` repartido en `page_*.py`, `common.py`, `switches.py` y `style.py`.
Pendiente de calidad: documentar las clases y funciones de la GUI y comprobar tipos con mypy.

## 2026-12-27 (tarde): portátil de 13,3", emisoras y dependencias de Arch
- **Ventana**: exigía 1584x752 (la página Altavoces marcaba el mínimo de todas). Ahora hay tres anchos
  (`WIDE`/`MEDIUM`/`NARROW` en `common.py`, `MainWindow.set_level`); cada página recoloca lo suyo en
  `self.responsive`. Al añadir una fila de botones, usar `wrap_row()`; dos columnas, `stack_at()`; cuatro
  tarjetas, `Tiles`. Medido con un sway sin pantalla (`WLR_BACKENDS=headless`) a escalas 1 a 3, es y en.
- **MPD con emisora**: `resolve_radio()` en `atlas_nowplaying.c`; la canción recordada ya no es solo la URL.
- **Arch**: `ARCH_DEPS` en el Makefile = línea del README (`tests/test_arch_deps.py`).
- Falta: que el usuario lo pruebe en la laptop.

## Para retomar
```bash
cd ~/GIT/audio-profile && git log --oneline -3
audio-profile history
audio-profile doctor
systemctl --user status audio-profile-watch.service
audio-profile auto status        # modo y perfil actual
```
