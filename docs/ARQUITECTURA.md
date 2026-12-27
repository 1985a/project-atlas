# Cómo está hecho Atlas

Guía para quien abre el código por primera vez. Para usar el programa, mira el
[README](../README.md); para compilar y contribuir, [DESARROLLO.md](DESARROLLO.md).

## Las tres piezas

```
                 ┌──────────────────────────────┐
  tú ──────────► │  atlas-audio  (GUI, Python)  │  solo muestra y guarda ajustes
                 └──────────────┬───────────────┘
                                │ ejecuta la CLI con --json
                 ┌──────────────▼───────────────┐
  tú ──────────► │  audio-profile  (CLI, C)     │  hace el trabajo
                 └──────────────┬───────────────┘
                                │ el mismo binario, en modo daemon
                 ┌──────────────▼───────────────┐
  systemd ─────► │  audio-profile watch         │  suspensión, perfiles
                 │  (audio-profile-watch.service)│  automáticos, base de volumen
                 └──────────────────────────────┘
```

- **La CLI y el daemon son el mismo programa en C.** `audio-profile watch` es el
  modo que se queda corriendo (lo arranca systemd al iniciar sesión).
- **La GUI no toca el audio**: llama a la CLI y lee sus archivos de estado. Por
  eso se puede cerrar y todo sigue funcionando.
- **Nunca se usa la shell** para ejecutar programas: todo pasa por `atlas_run()`
  con una lista de argumentos (ver `include/atlas.h`).

## Dónde vive cada cosa

| Carpeta | Contenido |
|---|---|
| `src/`, `include/` | Código C. Cada `atlas_X.c` tiene su `include/atlas_X.h`, que explica el módulo en su primer comentario. |
| `gui/atlasaudio/` | La GUI: `app.py` (ventana principal), `page_*.py` (una por página), `common.py` (piezas comunes), `switches.py`, `style.py` (CSS), `backend.py` (llamadas a la CLI), `widgets.py` (dibujos: ecualizador, altavoces). |
| `tests/` | Pruebas en C. `run-tests.sh` las ejecuta aisladas del usuario real. |
| `profiles/` | Perfiles de fábrica (`profiles/<id>/profile.conf`). |
| `hardware/<id>/` | Hardware DB: identidad de cada tarjeta, avisos conocidos y presets DSP. |
| `rules/auto.rules` | Reglas de fábrica de los perfiles automáticos. |
| `data/` | Servicio systemd y modo Audio de sway. |
| `docs/` | Esta guía, BUG-001, la nota de continuidad y las RFC. `docs/historico/` es el diseño v0.1. |

## Módulos en C

**Núcleo**

| Módulo | Qué hace |
|---|---|
| `main.c` | Lee el comando y llama al módulo que corresponde. |
| `atlas_util.c` | Utilidades comunes: lanzar procesos sin shell, leer/escribir archivos, rutas, `atlas.conf`, salida JSON. |
| `atlas_watch.c` | El daemon: suspensión (logind por D-Bus), eventos de la tarjeta (ALSA), perfiles automáticos y vigilancia de la base. |

**Audio**

| Módulo | Qué hace |
|---|---|
| `atlas_i18n.c` | Idiomas: `_("…")` devuelve el texto (escrito en español en el código) en el idioma elegido (`ui.language` = es/en/auto o `ATLAS_LANG`) con el catálogo `i18n/<idioma>.json`; lo que no esté traducido sale en español. Tablas estáticas con `N_()` y `_()` al usarlas. Comando `lang`. La ventana usa el mismo catálogo e idioma (`gui/atlasaudio/i18n.py`, `tr()`), preguntando a `audio-profile lang status --json`. `scripts/i18n.py` saca las frases (C, Python y nombre/descripción de `profiles/*/profile.conf`) y comprueba el catálogo. |
| `atlas_audio.c` | Foto del estado de audio (tarjetas, sinks, streams) vía `pactl -f json`. |
| `atlas_health.c`, `atlas_probe.c` | ¿Funciona el audio? Por niveles, hasta mirar si la tarjeta consume muestras de verdad. |
| `atlas_silence.c` | ¿Sale sonido de verdad? Escucha la captura What U Hear (y un tono de −70 dBFS si hay silencio) para detectar el chip mudo; `card-check`, `card-reset` (pkexec → `data/root/atlas-card-reset`). |
| `atlas_smartvol.c` | Smart Volume en cualquier tarjeta: el del chip si la salida actual lo tiene (control `FX: Smart Volume Playback Switch`), si no el de software: `compressor#90` (subida, Boosting), `compressor#91` (bajada) y `limiter#90` al final de los presets `Atlas_*`. En los archivos van como deben sonar fuera de los juegos; el daemon los ajusta en vivo por el socket de EasyEffects (`set_property`) tras cada carga de preset y al cambiar perfil, salida o configuración. Comando `smartvol`, sección del doctor. |
| `atlas_rt.c` | Tiempo real y micrófono: qué programas usan el audio (lo que suena, lo que graba, EasyEffects, PipeWire; los clientes PulseAudio cuentan como pipewire-pulse) y si su hilo de audio es SCHED_FIFO/RR; configuraciones de PipeWire sin `module-rt`; preset de entrada de EasyEffects que borra la voz; aviso del daemon (una vez por programa). Lo usa `doctor`. |
| `atlas_recover.c` | Recuperación escalonada: reabrir la tarjeta, reiniciar pipewire-pulse, reiniciar PipeWire. |
| `atlas_doctor.c` | Diagnóstico completo (`audio-profile doctor`). |
| `atlas_output.c` | Altavoces o auriculares (sigue el jack). |

**Perfiles y sonido**

| Módulo | Qué hace |
|---|---|
| `profile.c` | Lee los `profile.conf`. |
| `profile_apply.c` | Aplica un perfil: latencia (`pipewire_cmd.c`), DSP, sink/source por defecto, volumen. |
| `atlas_dsp.c` | Controles de la tarjeta por capas (ver abajo). |
| `atlas_base.c` | Tu audio base (importado de `asound.state`) y su vigilancia. |
| `atlas_auto.c` | Perfiles automáticos: qué suena, qué regla gana, pausa manual. |
| `atlas_steam.c` | Género de juegos de Steam (con caché; en el daemon, en segundo plano). |
| `atlas_eq.c` | Ecualizador según lo que suena: genera los presets `Atlas_*` desde tu preset base de EasyEffects (curvas de `presets/eq/families.conf`, volumen igualado) y los carga por el socket de EasyEffects solo cuando cambia la familia. |
| `atlas_tune.c` | Corrección de sala (cortes en graves, balance) y de auriculares (AutoEq: índice, búsqueda tolerante a erratas, promedio de mediciones). La suma `atlas_eq` al generar los presets. |
| `atlas_nowplaying.c` | Qué familia suena: canción de MPD (ruta → etiqueta → artista → carpeta → internet) o consola retro (núcleo de RetroArch, emulador, extensión del juego). |
| `atlas_genre.c` | Funciones puras: normalizar y clasificar géneros (`rules/genres.map`), votar por artista o carpeta. |
| `atlas_mpd.c` | Cliente mínimo del protocolo de MPD (sin bloquear: plazos de 300 ms; `idle` para avisos). |

**Hardware**

| Módulo | Qué hace |
|---|---|
| `atlas_hwdb.c` | Hardware DB: reconocer tarjetas por IDs estables, registrar nuevas, validar. |

**Capa heredada `ppm_*` (v0.1)**: los comandos de bajo nivel (`sinks`, `streams`,
`graph`, `move`, `volume`...) usan un registro propio de PipeWire
(`ppm_context.c`, `ppm_registry.c`...). Funciona, pero tiene otro estilo de
código; los módulos nuevos no deberían depender de ella.

## Flujos importantes

### Aplicar un perfil (`audio-profile apply video`)

1. `profile.c` lee `profiles/video/profile.conf`.
2. `profile_apply.c` fija rate/quantum en PipeWire.
3. `atlas_dsp.c` aplica las capas de la tarjeta, en este orden:
   `base` (altavoces) → `volumes` (tu volumen, Smart Volume incluido) →
   `headphones` (si hay auriculares) → efectos → `tweaks` (tus cambios sobre el
   perfil; solo con los efectos de cada perfil).
4. Los efectos son **los tuyos** (`personal.conf`), salvo que en `atlas.conf`
   pongas `profiles.effects=profile`.
5. Si lo pediste tú (no el automático), `atlas_auto.c` pausa el modo automático
   hasta que cambie lo que suena.

### Suspender y reanudar (BUG-001)

1. logind avisa con `PrepareForSleep(true)`; el daemon tiene un inhibidor que le
   da tiempo.
2. Guarda una foto, apaga el perfil de las tarjetas (cierra el PCM) y suelta el
   inhibidor.
3. Al reanudar: restaura perfiles y volúmenes, comprueba con la sonda y, si hace
   falta, recupera por niveles. Todo queda en `audio-profile history`.

### Tu audio base se mantiene sola

El daemon escucha los **eventos ALSA** de la tarjeta: no consulta nada mientras
no cambie un control. Cuando algo cambia, espera 2 s (para agrupar ráfagas) y
compara la tarjeta con tus capas; lo que no coincida lo restaura y lo anota en
el registro (`journalctl --user -u audio-profile-watch`). Si lo cambias tú desde
la GUI, `dsp set` lo guarda antes en `personal.conf`, así que no se revierte.

### Qué suena (perfiles automáticos)

El daemon mantiene abierto `pactl subscribe`, que avisa al instante cuando una
aplicación empieza o deja de sonar. Con cada aviso, `atlas_auto.c` mira los
streams, aplica las reglas y elige el de **mayor prioridad** (`priority=` en el
perfil; p. ej. `music` 80 gana a `cinema` 70). El ganador tiene que mantenerse
3 s antes de aplicarse. Como un cambio de pestaña en el navegador no genera
evento, hay además una comprobación cada 6 s. Si nada suena, el perfil no cambia.

### Ecualizador según lo que suena

Diseño completo en [RFC-ecualizador-genero.md](RFC-ecualizador-genero.md).
Cuando el ganador del modo automático lleva 3 s estable, `atlas_auto_tick` se
lo pasa a `atlas_eq_update`:
- **MPD** (perfil `music`): el daemon abre una conexión `idle player database`
  con MPD (`g_unix_fd_add`, sin sondeo) y solo al cambiar de canción pregunta
  `currentsong` y, si hace falta, 1–2 `count ... group genre`. Las votaciones
  se recuerdan en memoria hasta que MPD avisa de que cambió la base de datos.
  Si hay que ir a internet, lo hace `audio-profile genre-lookup` en otro
  proceso y el daemon lee la caché en las pasadas siguientes.
- **Retro** (perfil `retro`): `/proc/<pid>/maps` (núcleo libretro) o el
  binario; si sirve para varias consolas, la extensión del juego (línea de
  comandos o historial de RetroArch). Se repite solo si cambia el programa o
  cada 30 s.
- **Lo demás**: si lo cargado es un preset de Atlas, vuelve al base; un preset
  que elegiste a mano en EasyEffects no se toca. Un perfil con
  `easyeffects_preset=` usa ese.

El preset se envía a `$XDG_RUNTIME_DIR/EasyEffectsServer`
(`load_preset:output:<nombre>`) solo cuando cambia; si EasyEffects no está
abierto se reintenta en la siguiente pasada. Estado en
`~/.local/state/audio-profile/eq.json` (`audio-profile eq status`).

**Corrección** (`atlas_tune.c`): sala (`tune.room`, `tune.balance`) con altavoces,
AutoEq (`tune.headphones` + `headphones-eq.txt`) con auriculares. `atlas_eq_build_preset`
la suma después de la curva de la familia; como las 32 bandas se solapan, las ganancias
se ajustan por mínimos cuadrados sobre una rejilla fina (`fit_correction`, ~0.1 s para
todos los presets). Con corrección, la base que toca es `Atlas_Corregido`
(`atlas_eq_effective_base`). Al cambiar la corrección o el modo de salida
(`atlas_output_set`), `atlas_eq_correction_changed` rehace los presets y recarga el que
suena: EasyEffects relee el archivo aunque el nombre no cambie (medido).

El socket de EasyEffects acepta conexiones aunque su hilo principal esté bloqueado (visto
en 8.3.3: el audio pasa, pero los presets no cambian). Solo la CLI lo comprueba, con una
pregunta que espera respuesta (`get_last_loaded_preset`, 1,5 s); el daemon no espera.

## Archivos del usuario

| Ruta | Qué guarda |
|---|---|
| `~/.config/audio-profile/atlas.conf` | Ajustes (`clave=valor`). Los valores por defecto están en `atlas_util.c` (`conf_defaults`). El daemon lo relee si cambia. |
| `~/.config/audio-profile/hardware/<id>/dsp/` | Tus capas: `base.conf`, `volumes.conf`, `personal.conf`. |
| `~/.config/audio-profile/auto.rules` | Tus reglas de perfiles automáticos (mandan sobre las de fábrica). |
| `~/.local/state/audio-profile/` | Estado: `auto.json` (modo y perfil actual), `history.jsonl`, informes y copias. |
| `~/.cache/audio-profile/steam/` | Géneros de juegos ya consultados. |
| `~/.cache/audio-profile/genres/` | Familia de artistas consultados en internet (90 días; «no encontrado», 7). |
| `~/.config/audio-profile/{eq-families.conf,retro.map,genres.map}` | Tus curvas, consolas y géneros (mandan sobre los de fábrica). |
| `~/.config/audio-profile/headphones-eq.txt` | Corrección de auriculares (curva `GraphicEQ` de AutoEq, ya promediada). |
| `~/.local/state/audio-profile/autoeq-index.md` | Índice de AutoEq (se renueva cada semana). |
| `~/.local/share/easyeffects/output/Atlas_*.json` | Presets generados por `eq install` (se rehacen solos si tu preset base cambia). |
