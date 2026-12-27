# Project Atlas · audio-profile 0.2

Administración de audio para Linux sobre PipeWire, WirePlumber y ALSA, en dos formas de
trabajar:

- **`audio-profile`**: CLI en C. Diagnóstico, recuperación, perfiles, DSP y Hardware DB.
  Todos los comandos aceptan `--json`.
- **Atlas Audio** (`atlas-audio`): interfaz GTK4 + libadwaita (Wayland) que usa la CLI.

Hardware de referencia: Sound Blaster Z (CA0132) + Logitech X-530 5.1.

![Atlas Audio: inicio](docs/capturas/home.png)

<details>
<summary><b>Más capturas</b></summary>

| | |
|---|---|
| ![Perfiles y modo automático/manual](docs/capturas/profiles.png) | ![Efectos del DSP](docs/capturas/effects.png) |
| **Perfiles**: modo automático o manual y perfiles por uso | **Efectos** del DSP de la tarjeta |
| ![Ecualizador de 10 bandas](docs/capturas/eq.png) | ![Altavoces 5.1](docs/capturas/speakers.png) |
| **Ecualizador** de 10 bandas | **Altavoces**: prueba por canal, graves y audio base |
| ![Recuperación](docs/capturas/recover.png) | ![Hardware DB](docs/capturas/hardware.png) |
| **Recuperación** y protección al suspender | **Hardware**: tarjetas reconocidas por identidad estable |
| ![Mezclador](docs/capturas/mixer.png) | ![Diagnóstico](docs/capturas/diag.png) |
| **Mezclador** con el icono de cada programa y dispositivo | **Diagnóstico** con el comando exacto para cada arreglo |

</details>

## Instalar

En Arch Linux (y derivadas), todas las dependencias con una sola línea:

```bash
sudo pacman -S --needed base-devel git pipewire pipewire-audio pipewire-pulse pipewire-alsa wireplumber rtkit alsa-lib alsa-utils libpulse json-glib glib2 gtk4 libadwaita python-gobject python-cairo libdbusmenu-glib adwaita-icon-theme ttf-jetbrains-mono libnotify polkit curl easyeffects lsp-plugins-lv2 mda.lv2
```

Con el repositorio ya descargado, `make deps-arch` hace lo mismo. Si en vez de PipeWire usas
PulseAudio o JACK2, pacman te preguntará antes de sustituirlos.

Después, en cualquier distribución:

```bash
git clone https://github.com/1985a/project-atlas.git
cd project-atlas
make && make test
make install                         # en ~/.local (sin root, nada en /)
systemctl --user enable --now audio-profile-watch.service
```

Instalación de sistema: `sudo make install PREFIX=/usr`.
Si `audio-profile` no se encuentra, añade `~/.local/bin` a tu `PATH`.

En otras distribuciones hacen falta los equivalentes de esa lista: PipeWire con WirePlumber
0.5, `json-glib`, `glib2`, `alsa-lib`, `alsa-utils`, `libpulse`, GTK 4, libadwaita 1.7 o
posterior, PyGObject, pycairo y Dbusmenu (la bandeja).

Para el ecualizador según lo que suena hace falta además **EasyEffects** (`easyeffects`,
abierto o en modo servicio: `easyeffects --service-mode -w`). Opcionales: `mpd` (la música
que se reconoce) y `curl` (búsqueda de artistas en internet). Después de instalar:

```bash
audio-profile eq install      # genera los presets musicales Atlas_* en EasyEffects
```

Si no tienes un preset «Musica» en EasyEffects, se usa el de fábrica `Atlas_Base`
(ecualizador plano de 32 bandas, `presets/easyeffects/`). `audio-profile doctor` avisa si
falta EasyEffects.

## Lo esencial

```bash
audio-profile status [--probe]   # servicios · conexión · hardware · acústica
audio-profile doctor             # diagnóstico completo con comando de arreglo
audio-profile recover            # escalera verificada (ver docs/BUG-001.md)
audio-profile test-tone          # ¿se oye?
audio-profile card-check         # ¿sale sonido de verdad? (What U Hear de la tarjeta)
audio-profile card-reset         # reiniciar la tarjeta que quedó muda (pide contraseña)
audio-profile history            # cada reanudación/recuperación registrada
```

Flujo ante "no se oye": `status` → `card-check` → `recover` → `test-tone`.

**Tarjeta muda al volver de una máquina virtual.** Si prestas la Sound Blaster a una VM
(passthrough PCI), puede volver a Linux reproduciendo pero sacando silencio digital: la
tarjeta «funciona» y no se oye nada. El daemon lo detecta cuando la tarjeta vuelve
(escucha su captura What U Hear y, si hace falta, un tono de −70 dBFS) y abre una terminal
que pide tu contraseña para reiniciarla (reset PCI y recarga del driver). El ayudante root
se instala una vez con `sudo make install-root`; se desactiva con
`card.auto_check=no` en `~/.config/audio-profile/atlas.conf`.

## Perfiles

| Perfil | Uso | Latencia | DSP |
|---|---|---|---|
| `fps` | shooters | 2.7 ms | pasos 2–4 kHz, graves contenidos |
| `racing` | carreras | 5.3 ms | 62–125 Hz arriba (con auriculares, X-Bass fuerte) |
| `adventure` | aventura / RPG | 5.3 ms | cinemático, Dialog Plus |
| `gaming` | juegos en general | 5.3 ms | equilibrado |
| `retro` | RetroArch / emuladores | 5.3 ms a 48 kHz | Surround (estéreo → 5.1), Crystalizer |
| `video` | YouTube / Twitch | auto | Dialog Plus, Surround |
| `cinema` | películas 5.1 | 10.7 ms | mezcla nativa + diálogo |
| `music` | música | 10.7 ms, rate nativo | loudness suave |
| `browsing` | navegar | 21 ms | voces claras |
| `voice` · `streaming` · `night` · `reference` | llamadas · OBS · noche · sin efectos | | |

Los efectos de la tarjeta de cada perfil están pensados para Sound Blaster Z + Logitech X-530
en 5.1 (`hardware/ca0132/dsp/`). Con altavoces, los graves de los satélites van al
subwoofer por debajo de 120 Hz; X-Bass solo actúa con auriculares (el driver lo apaga en
5.1). **Smart Volume no es de ningún perfil**: va con tu volumen (`volumes.conf`), así que
lo que elijas se mantiene con todos los perfiles y los presets no cuentan con él.
Lo que cambies a mano se guarda encima del perfil (`tweaks.conf`; `audio-profile dsp reset`
vuelve a los ajustes de fábrica).

```bash
audio-profile list | show <p> | apply <p> | reset
```

### Base de volumen (tu `asound.state`)

Tu archivo de alsactl es la base de **todos** los perfiles. Al aplicar un perfil se
aplican tres capas en orden:

1. `base`: configuración de altavoces (salida, 5.1, full-range, redirección de graves).
2. `volumes`: volumen y switch de cada canal, más los ajustes de captura.
3. `<perfil>`: solo efectos y ecualizador.

```bash
audio-profile base import          # lee ~/.config/asound.state (una vez, o al cambiarlo)
audio-profile base save            # tus volúmenes y altavoces actuales pasan a ser la base
audio-profile base show | apply
```

La importación también crea el perfil **«Mi sonido»** (`personal`) con tus efectos de
siempre.

**Protección de la base** (`audio-profile base hw-lock on`). Por defecto PipeWire usa el
mezclador de hardware como volumen del sink y lo reescribe al reconstruir la tarjeta
(suspensión, recuperación, auriculares). Comprobado: Master pasaba de 80 a 95, Front de 95 a 87
y PCM de 237 a 252. El bloqueo activa `api.alsa.soft-mixer` solo para esa tarjeta: el volumen
de las apps pasa a ser software y el hardware conserva tu base siempre. El daemon aplica la base y el perfil actual al iniciar sesión, así que ya no hace
falta `alsactl --file ~/.config/asound.state restore`.
`audio-profile dsp apply x530-graves-al-sub` prueba la gestión de graves recomendada
(satélites no full-range, 120 Hz); `base save` la adopta. El crossover del driver CA0132
va en pasos de 10 Hz (tabla `float_xbass_xover_lookup`).

Los presets están en `hardware/<id>/dsp/<perfil>.conf`; los tuyos, que tienen prioridad, en
`~/.config/audio-profile/hardware/<id>/dsp/`.
Para personalizar un perfil, ajusta los efectos en la GUI y guárdalos con el mismo nombre
(`audio-profile dsp save fps`). Tu versión tiene prioridad.

### Automáticos

El daemon `watch` elige el perfil según lo que suena:
- **ejecutable** del programa;
- **MPRIS**: título y URL de lo que reproduce el navegador, aunque la pestaña esté en
  segundo plano (`title~`, `url~`);
- **juego de Steam**: por ID conocido o por **género automático** (`genre=racing|fps|adventure`).
  El género se calcula con las etiquetas votadas de SteamSpy, o de la tienda de Steam si
  SteamSpy no tiene datos; se guarda en caché y solo se envía el número del juego.
  Ver o forzar: `audio-profile steam-genre <appid>`. Desactivar: `auto.steam_lookup=no`.

### Ecualizador según lo que suena (EasyEffects)

Atlas decide qué suena y EasyEffects lo ecualiza: salsa, merengue/bachata
(tropical), urbano, rock, pop, electrónica, y juegos o música de consola de
8 y 16 bits.

```bash
audio-profile eq install           # genera los presets Atlas_* desde tu preset «Musica»
audio-profile eq status            # familia, preset y por qué
audio-profile eq why <archivo>     # qué familia daría una canción de MPD
audio-profile eq on|off            # off vuelve a tu preset base
audio-profile eq base <preset>     # usar otro preset de EasyEffects como base
audio-profile eq online on|off     # buscar artistas desconocidos en internet
```

- **Canciones de MPD**: carpeta (`Salsa/`, `Reggaeton/`...) o extensión de consola, luego
  la etiqueta de género, luego el resto de canciones del artista o de la carpeta y, si no,
  internet (MusicBrainz o iTunes; solo se envía el nombre del artista, con caché).
- **Emisoras de internet en MPD**: el género que anuncia la emisora (etiqueta o cabecera
  `icy-genre` de su servidor); si no lo dice, el artista de cada canción («Artista - Título»),
  que se busca igual que en las canciones; y por último un género claro en su nombre («Salsa
  FM»; «From the house» no cuenta como música house). Si no hay nada, el preset
  `Atlas_Radio` (voz clara, sin subir los agudos ya comprimidos de la radio). Para fijar una
  emisora a mano, pon una palabra de su nombre en `~/.config/audio-profile/genres.map`
  (p. ej. `electronica *cadena_dance*`). `eq why <URL>` explica qué elegiría.
- **Juegos**: núcleo de RetroArch cargado o emulador (`rules/retro.map`); para
  emuladores de varias consolas, la extensión del juego.
- Los presets tienen los mismos efectos que tu base y solo cambian el ecualizador: el
  cambio no corta el sonido y el volumen percibido se iguala. Las consolas usan un
  ecualizador plano, lo más fiel posible al original.
- Fuera de la música y de los juegos retro, Atlas solo deshace su propio cambio: un
  preset que elijas a mano en EasyEffects se respeta.
- No analiza el audio (costaría CPU todo el tiempo): todo sale de los datos de la canción.
- Tus curvas en `~/.config/audio-profile/eq-families.conf` (formato en
  `presets/eq/families.conf`).

```bash
audio-profile eq compare on|off    # oír tu base al mismo volumen (y volver)
```

En la GUI (página Ecualizador) es un botón: mientras lo mantienes pulsado suena tu base, y al
soltarlo vuelve el preset. Como el volumen ya está igualado, la comparación es justa: el
preset no gana solo por sonar más fuerte.

### Corrección de sala y de auriculares

Atlas suma una corrección a todos los presets que genera y a una copia de tu base
(`Atlas_Corregido`, que ocupa su lugar mientras haya corrección). Solo vale la del modo de
salida actual: al pasar de altavoces a auriculares, los presets se rehacen con la otra.

```bash
audio-profile eq room 63:-4 100:-3            # altavoces: bajar las notas graves que retumban
audio-profile eq room off
audio-profile eq balance -5                   # altavoces: centrar la imagen (-50..50; 0 = centro)
audio-profile eq headphones search hd600      # auriculares: buscar el modelo en AutoEq
audio-profile eq headphones set "Sennheiser HD 600"
audio-profile eq headphones off
```

- **Sala** (GUI: Altavoces → Prueba de sala): toca 7 notas graves (40–160 Hz), marcas las
  que retumban y Atlas les baja el volumen solo a ellas. Todo de oído, sin micrófono. El
  ecualizador de EasyEffects tiene bandas que se solapan, así que Atlas ajusta todas a la
  vez para que la respuesta final sea la pedida.
- **Centrado**: suena izquierda, centro, derecha y centro; si el centro no queda delante
  de ti, mueve el balance.
- **Auriculares**: mediciones de laboratorio publicadas en
  [AutoEq](https://github.com/jaakkopasanen/AutoEq) (oratory1990, crinacle, Rtings...),
  hacia la curva Harman. Si hay varias del mismo modelo se promedian (hasta 4). Solo se
  envía a GitHub el nombre del archivo que se descarga; el índice se guarda una semana.
- `audio-profile doctor` avisa si los graves se refuerzan dos veces (X-Bass de la tarjeta y
  Bass Loudness o Bass Enhancer de EasyEffects a la vez) y si EasyEffects está abierto pero
  no responde (el audio pasa, pero no cambia de preset).

### Auriculares

```bash
audio-profile output [status|speakers|headphones|toggle]
```

En modo auriculares:
- la tarjeta pasa a `Output Select=Headphone`;
- PipeWire usa estéreo, para que el 5.1 se mezcle bien;
- cada perfil usa su variante `<perfil>.hp` (surround virtual y la mitad de X-Bass);
- tu base de volumen se mantiene.

En un portátil (altavoces y jack en la misma tarjeta), al enchufar los auriculares se abre una
ventana para elegir: usar los auriculares o seguir por los altavoces. Si no eliges en 20 s, suena
por los auriculares; al desenchufarlos vuelve siempre a los altavoces. Se apaga con «No volver a
preguntar», en la página Altavoces o con `output.ask=no`.

Con `output.follow_jack=yes` el modo cambia solo al enchufar o desenchufar. Reacciona a los
cambios del jack, porque el de la Sound Blaster Z puede marcar "on" siempre. En sway es la
tecla `h` del modo Audio. Las reglas están en
`rules/auto.rules`; las tuyas, que se leen antes, van en `~/.config/audio-profile/auto.rules`.

```bash
audio-profile auto status          # qué suena y qué perfil le toca
audio-profile auto assign racing steam=244210
audio-profile auto on|off          # aplicar a mano pausa el modo automático
```

## Opciones

Todo está también en la GUI, en la página **Opciones** (y el asistente de niveles en **Altavoces**).

### EasyEffects sin bloqueos

```bash
audio-profile ee status            # abierto/bloqueado, servicio, salida, excluidos
audio-profile ee autostart on      # abrirlo al iniciar sesión (atlas-easyeffects.service)
audio-profile ee restart           # reiniciarlo ya
audio-profile ee watchdog on|off   # el daemon lo reinicia solo si se bloquea (por defecto, sí)
audio-profile ee keep-open on|off  # abrirlo si está cerrado y hace falta (por defecto, sí)
audio-profile deps [status|install] # programas que faltan, e instalarlos en Arch
audio-profile ee launcher on       # que el acceso directo del menú también lo abra así
```

EasyEffects 8 (Qt Quick) se bloquea en Wayland cuando su ventana no se ve: el audio sigue,
pero no cambia de preset. Atlas lo arranca con `QSG_RENDER_LOOP=basic`, que lo evita.

### Música en todos los altavoces

`audio-profile upmix on|off` reparte la música estéreo por los 5 altavoces, como un
decodificador pasivo de Pro Logic II:

- **central**: lo que suena igual en los dos canales (normalmente la voz), que se resta en
  parte de los frontales para que no suene repetido y el estéreo se abra;
- **traseros**: sobre todo el ambiente (0,866·L − 0,5·R y 0,5·L − 0,866·R), desfasados 90°,
  sin agudos altos y con un retraso de 10–12 ms;
- **graves**: los sigue mandando la tarjeta al subwoofer.

`upmix mode suave|fiesta`: **suave** deja la voz delante y el ambiente discreto detrás (medido:
la voz llega a los traseros 19 dB más baja); **fiesta** pone los traseros casi al nivel de los
frontales para llenar la sala. Es un filtro de PipeWire (`atlas-upmix.service`) entre
EasyEffects y la tarjeta; con auriculares se aparta solo. Todo lo que pasa por EasyEffects
(también los juegos) se reparte igual.

### 5.1 directo para vídeo y juegos

EasyEffects trabaja en estéreo: una película 5.1 que pasa por él llega mezclada a dos canales.
`audio-profile surround on` saca de EasyEffects los reproductores de vídeo (mpv, VLC,
Celluloid, Kodi…), que van directos a la tarjeta con sus 6 canales.
`surround add|remove <programa>` cambia la lista.

También van directos los juegos de Wine/Proton (casi todos los de Steam). Esos juegos solo se
identifican ante EasyEffects por el nombre de su stream, así que Atlas lo añade a la lista la
primera vez que suena cada juego (EasyEffects se reinicia una vez, unos 3 segundos) y desde ahí
llega a la tarjeta con sus 6 canales: el motor por el central y los graves por el subwoofer.
Los efectos de la tarjeta (el perfil del juego) se siguen aplicando; el ecualizador de
EasyEffects no.

### Bajar la música con vídeos, juegos y llamadas

`audio-profile duck on|off` y `duck level <5-90>`: mientras suena un vídeo (un reproductor
que dice por MPRIS que está reproduciendo) o alguien habla en una llamada (rol `phone`, un
programa de `duck.call_apps` o un navegador con el micrófono abierto), la música de MPD baja
a ese % de lo que se oía, de forma suave, y vuelve poco a poco. Nunca la deja en silencio.
También baja con un juego o un emulador abierto (`duck with-games off` lo quita). Viene
encendido y sirve con cualquier tarjeta; se quita con `duck off` o en la página Opciones.

### Smart Volume en cualquier tarjeta

`audio-profile smartvol [status|on|off|mode normal|loud|night|level 0-100]`: nivela la
mezcla completa (sube lo flojo, baja lo fuerte): si entra un vídeo encima de la música, la
música queda debajo pero se sigue oyendo. Si la tarjeta trae Smart Volume (Sound Blaster),
lo hace su chip y estos mandos lo ajustan; si no, Atlas lo hace por software con tres etapas
al final de los presets `Atlas_*` de EasyEffects (compresor de subida, de bajada y
limitador). Viene encendido; en los perfiles de juegos se pausa. `smartvol engine software`
fuerza el de software (para comparar en una Sound Blaster: el chip se apaga mientras tanto);
`engine auto` lo deja como estaba.

### Noche por horario

`audio-profile night on|off` y `night hours 23:00 07:00`: en ese horario el modo automático
usa el perfil Noche para música, vídeo y navegación; los juegos conservan el suyo.

### Asistente de altavoces

```bash
audio-profile speakers test fl|fr|fc|lfe|rl|rr|all   # ruido rosa por un altavoz
audio-profile speakers level                         # niveles respecto a los frontales
audio-profile speakers level center -2               # y se guarda en tu base de volumen
audio-profile speakers sweep                         # barrido 40-250 Hz: el paso al subwoofer
```

El ruido de los satélites va de 500 Hz a 2 kHz y el del subwoofer de 30 a 100 Hz, para que la
redirección de graves no se mezcle en la comparación.

### Crossfeed para auriculares

`audio-profile eq crossfeed on|off`: añade a los presets de Atlas un crossfeed suave (700 Hz,
6 dB). Solo con auriculares.

### Bandeja, atajos y móvil

- `audio-profile tray on`: icono en la bandeja. Clic izquierdo: abre Atlas Audio; clic
  derecho: perfil, salida y estas opciones; rueda: volumen.
- sway, modo Audio (`$mod+Shift+a`): `u` 5 altavoces, `d` 5.1 directo, `b` bajar música,
  `z` noche, `k` reiniciar EasyEffects.
- `audio-profile remote on`: una página para el móvil en tu red local (puerto 8765) con
  volumen, música, salida, perfiles y opciones. Cada petición lleva una clave de 128 bits que
  va en el fragmento del enlace (`#…`), así que no viaja en la URL que ve el servidor.
  `remote new-key` invalida el enlace anterior.

### Llevar tus ajustes a otro PC

```bash
audio-profile settings export atlas-ajustes.tar.gz   # tu configuración + presets de EasyEffects
audio-profile settings import atlas-ajustes.tar.gz   # guarda antes los de ahora
```

Al importar solo se aceptan esas dos carpetas (nada de rutas absolutas ni `..`). La clave del
móvil no se exporta.

## Hardware DB

```bash
audio-profile devices              # identidad estable + coincidencia en la DB
audio-profile hardware-info ca0132
audio-profile hardware-register 3  # registra sin duplicar (en ~/.config)
audio-profile hardware-validate
```

Los resultados de coincidencia son: única, ninguna, ambigua (dos entradas) o parcial (mismo
chip, otro modelo: `--link` o `--new`). Nunca se usan IDs de PipeWire como clave, y los
archivos versionados no se modifican.

## Plugins fuera de `/`

```bash
scripts/plugins-external.sh [--dir /mnt/disco16t/plugins_audio] [paquete ...]
```

Descarga los paquetes de plugins de Arch sin root, verifica el SHA-256 contra la base de
datos de pacman, extrae solo los plugins y declara `LV2_PATH`, `LADSPA_PATH`, etc. en
`~/.config/environment.d`.

## Archivos

| Ruta | Contenido |
|---|---|
| `~/.config/audio-profile/atlas.conf` | opciones (`watch.*`, `recover.*`, `probe.*`, `eq.*`, `tune.*`, `upmix.*`, `surround.*`, `duck.*`, `smartvol.*`, `night.*`, `ui.language`, `ee.*`, `remote.*`, `card.*`) |
| `~/.config/audio-profile/remote.key` | clave del control desde el móvil (solo tu usuario) |
| `~/.config/audio-profile/headphones-eq.txt` | curva de corrección de tus auriculares (AutoEq) |
| `~/.config/audio-profile/{profiles,hardware,presets,snapshots}` | datos del usuario |
| `~/.local/state/audio-profile/` | historial, informes, copias ALSA, estado |

### Idioma (español / inglés)

Atlas habla español por defecto. Para pasarlo a inglés (o que siga el idioma del sistema):

```bash
audio-profile lang en      # en · es · auto (el del sistema si es español o inglés; si no, inglés)
audio-profile lang         # idioma en uso y ajuste
ATLAS_LANG=en audio-profile doctor   # solo para una orden
```

También desde la ventana: Opciones → Idioma (se ve al volver a abrir Atlas Audio; el aviso trae
«Reabrir ahora»). Cambia todo a la vez: la ventana, la bandeja, la página del móvil, los mensajes
de `audio-profile` y los nombres de los perfiles. El ajuste es `ui.language` en `atlas.conf`.

## Para desarrolladores

- [docs/ARQUITECTURA.md](docs/ARQUITECTURA.md): qué hace cada módulo y cómo se conectan.
- [docs/DESARROLLO.md](docs/DESARROLLO.md): compilar, `make test` / `make test-asan` / `make lint` y las reglas del código.

Más: [docs/BUG-001.md](docs/BUG-001.md), [CHANGELOG.md](CHANGELOG.md).

## Licencia

Copyright (C) 2026 Wagner

Este programa es software libre: puedes redistribuirlo y modificarlo bajo los términos de
la **GNU General Public License versión 3** o (a tu elección) cualquier versión posterior,
publicada por la Free Software Foundation. Se distribuye con la esperanza de que sea útil,
pero **sin ninguna garantía**. Texto completo en [LICENSE](LICENSE).

`SPDX-License-Identifier: GPL-3.0-or-later`
