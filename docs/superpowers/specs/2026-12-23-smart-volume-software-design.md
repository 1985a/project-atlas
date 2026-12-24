# Smart Volume por software (cualquier tarjeta)

Fecha: 2026-12-23 · Estado: aprobado (23-12)

## Por qué

En la Sound Blaster Z, cuando suena un vídeo fuerte encima de la música, la música queda
debajo pero se sigue oyendo. Eso lo hace **Smart Volume**, un nivelador automático que
corre en el DSP de la tarjeta (firmware `ctefx*.bin`). El driver de Linux (`ca0132.c`)
no tiene algoritmo propio: solo lo enciende (`FX: Smart Volume Playback Switch`), le pasa
un nivel 0–100 (`FX: Smart Volume Playback Volume`, defecto de Creative 74, el usuario usa
66) y un modo (`FX: Smart Volume Setting` = Normal | Loud | Night; en Loud y Night el nivel
no cuenta). Actúa sobre la **mezcla completa**, no por programa. No existe ninguna función
«SmartAudio» ni de bajada por programa en el driver (revisado el 23-12).

El usuario quiere ese comportamiento en **cualquier tarjeta** de sonido, no solo en la SBZ.

## Objetivos

- Un nivelador de la mezcla completa que imite al Smart Volume de la SBZ, con los mismos
  mandos: encendido, nivel 0–100 y modo Normal / Fuerte / Noche.
- En tarjetas **con** Smart Volume de hardware (la SBZ) se sigue usando el del chip, como
  hoy. El de software solo actúa donde no hay hardware.
- Se apaga en los perfiles de juegos (gaming, retro, fps, racing, adventure), igual que hoy
  el de hardware (aplanaría el motor y los efectos).
- Sin consumo extra apreciable y sin depender de la ventana de Atlas (todo en el daemon).

## No objetivos

- No sustituye la bajada de música en vídeos y llamadas (`duck`): las dos conviven.
- No es un ecualizador ni un analizador; no se mide el audio en vivo desde Atlas.
- No toca los presets propios del usuario (`Musica_X530_…`, etc.).

## Lo que lo haría un fracaso aunque «funcione»

- Que suba de golpe el volumen (bombeo audible, saltos al empezar/parar algo).
- Que recorte o distorsione (sin limitador al final).
- Que en la SBZ se sumen los dos niveladores (doble compresión).
- Que anule la bajada de música (`duck`): con el nivelador activo, la música bajada debe
  seguir notándose claramente más baja.
- Que deje la música en silencio o cambie el volumen sin que el usuario lo pida.

## Enfoques considerados

- **A. Dentro de EasyEffects (elegido por el usuario).** Atlas ya exige EasyEffects y todo
  el sonido pasa por él. Se añade al final de la cadena un compresor + limitador (LSP, ya
  incluidos en EasyEffects). Sin nodos nuevos ni latencia añadida. Contra: solo actúa con
  los presets de Atlas cargados.
- **B. Nodo aparte de PipeWire** (como `atlas-upmix`) con el compresor LV2 de LSP. Actúa
  con cualquier preset e incluso sin EasyEffects, pero añade un nodo, riesgo de bucles de
  enrutado (lección del upmix) y la dependencia `lsp-plugins-lv2`. Descartado.

## Diseño (A)

### Cadena

Al final de `plugins_order` de cada preset que genera o instala Atlas se añaden
`compressor#0` y `limiter#0` (si ya hay un limitador, como en `Atlas_Auriculares`, se
reutiliza y el compresor va justo antes). En el archivo, el compresor nuevo va **con bypass**
y el daemon lo activa y ajusta en vivo. *(Decisión de Claude:)* un limitador que ya existía
en el preset nunca se pasa a bypass (protege los auriculares); con el nivelador apagado o
con el chip actuando, el daemon le devuelve los valores que tiene en el archivo del preset
(se leen de ahí, no se guardan aparte). Si el preset no tenía limitador, el nuevo va con
bypass cuando el nivelador está apagado.

Presets afectados: las familias generadas (`Atlas_Salsa`, `Atlas_Retro_16bit`, …),
`Atlas_Corregido` y las bases de fábrica `Atlas_Base` y `Atlas_Auriculares`. Si el usuario
eligió una base propia (`eq base <preset>`), esa base no se toca (regla actual: nunca se
pisa una base): las familias generadas a partir de ella sí llevan el nivelador, y el doctor
avisa de que con la base sola no hay nivelador.

### Control en vivo

EasyEffects 8 acepta por su conector local (`$XDG_RUNTIME_DIR/EasyEffectsServer`, el que ya
usa Atlas para `load_preset`):

- `set_property:output:<plugin>:<n>:<clave>:<valor>`
- `get_property:output:<plugin>:<n>:<clave>` (comprobado el 23-12: devuelve el valor, o
  `error_plugin_not_found` si el plugin no está en el preset cargado).

El daemon aplica el estado deseado (bypass y parámetros) **después de cada carga de
preset** y cuando cambian el perfil o la configuración. Sin sondeo: solo en esos eventos.

### Qué imita: bajar lo fuerte y también subir lo flojo

*(Decisión del constructor, Claude.)* El chip no solo baja lo fuerte: también sube mucho lo
flojo (medido: un tono de −70 dBFS sale ~28 dB más alto; el sistema del usuario depende de
ello, MPD al 15 %). Un compresor descendente con ganancia fija no lo imita. Por eso el
nivelador es de tipo **control automático de ganancia**: lleva la mezcla hacia un nivel
objetivo, subiendo lo flojo hasta un máximo y bajando lo fuerte, con una puerta para que el
silencio y el ruido de fondo (por debajo de ~−60 dBFS) no se suban. Con el compresor de LSP
de EasyEffects esto se monta con su modo de subida («boosting») o combinando compresión
ascendente y descendente; el montaje exacto queda al constructor, el comportamiento no.
El tono de mantenimiento de `card-check` va directo a la tarjeta (`hw:`), no por
EasyEffects, así que no le afecta; comprobarlo.

### Modos

Ajustes de partida (a afinar midiendo, ver Pruebas). «Subida máx.» es lo máximo que se sube
lo flojo:

| Modo | Nivel objetivo | Subida máx. | Relación (bajar) | Ataque / liberación | Techo del limitador |
|---|---|---|---|---|---|
| Normal | −20 dBFS | según el nivel 0–100 (0 → 0 dB, 100 → +24 dB; 74 ≈ +18) | 3:1 | 20 / 300 ms | −1 dBFS |
| Fuerte | −16 dBFS | +24 dB | 4:1 | 15 / 250 ms | −1 dBFS |
| Noche | −24 dBFS | +18 dB | 8:1 | 10 / 150 ms | −3 dBFS |

Como en el hardware, el nivel solo cuenta en Normal.

### Configuración (`~/.config/audio-profile/config`)

- `smartvol.enabled` = `yes` | `no` (`smartvol on|off`). Defecto `yes` (decidido el 23-12: «haz lo que creas mejor»; igual que la SBZ, que lo trae activado). En la SBZ no cambia nada.
- `smartvol.engine` = `auto` (hardware si **la salida actual** es una tarjeta con el control
  `FX: Smart Volume Playback Switch`, si no software) | `software`. *(Decisión de Claude:
  sigue a la salida actual; si suena por HDMI, un USB o los auriculares de otra tarjeta, el
  chip no está en el camino y actúa el software. El daemon lo vuelve a decidir cuando cambia
  la salida, con el mismo evento que ya usan surround/upmix.)*
- `smartvol.mode` = `normal` (defecto) | `loud` | `night`.
- `smartvol.level` = 0–100, defecto 74 (el de Creative).
- Con `software` en una tarjeta con hardware, el de hardware se apaga mientras dure (para
  no sumar dos) y vuelve al quitarlo. Sirve sobre todo para comparar en la SBZ.
- En la SBZ con `auto` no cambia nada de lo actual: `volumes.conf` sigue mandando. *(Decisión
  de Claude: un solo juego de mandos.)* Los mandos de Atlas (CLI y ventana) actúan sobre el
  motor que esté activo: con el chip escriben en `volumes.conf` como ya hace
  `audio-profile dsp set "FX: Smart Volume…"` (clase volumen), y con software en `smartvol.*`.
  Al pasar la SBZ a `software`, `smartvol.level/mode` se inicializan con los del chip (66,
  Normal) para comparar en igualdad.

### Mandos

- CLI: `audio-profile smartvol [status|on|off|engine auto|software|off|mode normal|loud|night|level N]`.
- Ventana de Atlas, página Opciones: interruptor, selector de modo y deslizador de nivel
  (gris salvo en Normal); muestra si actúa el chip o el software.
- Doctor: sección que dice qué motor actúa, si el preset cargado tiene el nivelador y si
  alguno de los dos está duplicado.

## Pruebas

- Unitarias: inserción en `plugins_order` (con y sin limitador previo, sin duplicar al
  regenerar), traducción modo/nivel → parámetros, elección de motor según la tarjeta.
- En vivo, en la SBZ, con `engine software`: medir con What U Hear (`hw:<card>,2`) la misma
  señal (música + vídeo encima) con el Smart Volume del chip y con el de software, y ajustar
  la tabla de modos hasta que la diferencia de nivel y de bajada sea parecida. Al terminar,
  volver a `engine auto` y comprobar que el Smart Volume del chip queda como estaba.
- Comprobar que con el nivelador activo la bajada de música (`duck`) sigue siendo de al
  menos ~7 dB efectivos.
- `make test && make test-asan && make lint`; CPU del daemon sin cambios apreciables.

## Lo que queda al constructor

- Nombres exactos de las claves LSP en EasyEffects 8.3.3 (compresor/limitador) y su formato.
- El reparto en módulos (probablemente un `atlas_smartvol.c` nuevo).
- Valores finales de la tabla, según las mediciones.
- Textos de la ventana y del doctor (en el tono de los actuales).
