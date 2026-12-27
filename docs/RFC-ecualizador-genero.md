# RFC · Ecualizador según lo que suena (Atlas 0.3)

Estado: aprobado por el usuario el 2026-12-06.

## Qué hace

Atlas ya elige el perfil (rate/quantum) según el programa que suena. Ahora,
además, elige el **preset de ecualizador de EasyEffects** según el **género**
de la música o la **consola** del juego retro:

| Suena | Preset |
|---|---|
| MPD con salsa | `Atlas_Salsa` |
| MPD con merengue o bachata | `Atlas_Tropical` |
| MPD con reguetón, hip-hop, rap, trap, dembow | `Atlas_Urbano` |
| MPD con rock, metal, punk | `Atlas_Rock` |
| MPD con pop, baladas | `Atlas_Pop` |
| MPD con electrónica (house, trance, techno…) | `Atlas_Electronica` |
| Juego o música de 8 bits (NES, Game Boy, Master System…) | `Atlas_Retro_8bit` |
| Juego o música de 16 bits (SNES, Mega Drive, PC Engine…) | `Atlas_Retro_16bit` |
| Cualquier otra cosa, o género desconocido | tu preset base (`Musica`) |

Atlas decide; EasyEffects solo aplica. Todo funciona sin la GUI abierta.

## Decisiones (medidas, no supuestas)

1. **Mismo encadenado de efectos en todos los presets.** Medido el 06-12:
   cambiar a un preset con otros plugins deja **~21 ms de silencio** (clic);
   cambiar entre presets con los mismos plugins y solo otros valores, **0 ms**.
   Por eso los presets de género se **generan a partir de tu preset base**
   (`eq.base_preset`, hoy `Musica`: `bass_loudness` + ecualizador de 32
   bandas) cambiando solo las ganancias del ecualizador.
2. **Curvas relativas a tu base.** Cada familia define una curva de ajuste
   (`presets/eq/families.conf`) que se suma a la de tu preset base, así se
   conserva tu ajuste para los X-530. Las familias retro usan modo `flat`:
   ecualizador plano, lo más fiel posible a la consola (los emuladores ya
   imitan los filtros del hardware original).
3. **Mismo volumen percibido.** Se calcula la respuesta real de los 32 filtros
   (campana RBJ) con ruido rosa y se compensa con la ganancia de salida del
   ecualizador, para que cambiar de preset no suba ni baje el volumen.
4. **Orden para saber el género de una canción de MPD** (para en el primero
   que acierta):
   1. Extensión de música de consola (`.nsf`, `.gbs` → 8 bits; `.spc`, `.vgm`… → 16 bits)
      y carpetas de la ruta (`MUSIC/The Pro/Salsa/...`). Van primero porque
      las carpetas son una clasificación hecha a mano: en la biblioteca hay
      canciones de `Salsa/` con etiquetas descargadas como «Blues».
   2. Etiqueta `Genre` (normalizada: minúsculas, sin acentos, sin «(17)»).
      Etiquetas que no informan («Latin», «Other», «Unknown», webs…) se
      ignoran; un género real sin familia propia (jazz, blues…) → preset base.
   3. Votación con el resto de canciones **del mismo artista** en tu biblioteca
      (si el artista es una colaboración, «A, B» o «A feat. B», también con A).
   4. Votación con las canciones **de la misma carpeta**.
   5. Internet: MusicBrainz y, si no sabe, iTunes; solo el nombre del
      artista, desactivable con `eq.online_lookup=no`. En un proceso aparte y
      con caché. Mientras contesta se deja el preset que haya; si en 2 min
      no contesta, el base.
   Una **emisora de internet** (URL sin duración) sigue otra cadena, porque su ruta no
   dice nada y la URL no cambia con la canción: etiqueta `Genre` →
   cabecera `icy-genre` de su servidor (en un proceso aparte, con la misma caché) →
   artista de «Artista - Título» en la biblioteca y en internet → nombre de la emisora
   (sin palabras corrientes: «From the house» no es música house) → familia `radio`
   (`Atlas_Radio`). Siempre acaba en un preset.
   Medido en la biblioteca: 66 % trae etiqueta; la ruta resuelve ~25.800 de
   las ~36.900 sin etiqueta.
5. **Juegos retro**: núcleo de RetroArch cargado (`/proc/<pid>/maps`,
   `*_libretro.so`) → consola (`rules/retro.map`). Núcleos multiconsola
   (genesis_plus_gx, picodrive…) se resuelven con la extensión del juego en el
   historial de RetroArch. Emuladores sueltos (snes9x, bsnes…) por binario.

## Recursos

- **Cero sondeos nuevos.** MPD avisa del cambio de canción por su protocolo
  `idle` (un socket abierto, 0 % CPU esperando). Solo entonces se pregunta la
  canción y, si hace falta, 1–2 consultas locales (`count ... group genre`).
- Resultados por artista y carpeta en memoria (tabla acotada); se vacían si
  MPD avisa de que cambió la base de datos.
- El daemon **nunca espera a la red**: MusicBrainz/iTunes van en
  `audio-profile genre-lookup` aparte (como Steam), una consulta a la vez,
  con caché en `~/.cache/audio-profile/genres/` (90 días; fallos 7 días).
- Retro: `/proc/<pid>/maps` solo se lee cuando cambia el proceso o el título
  de la ventana, o cada 30 s (RetroArch cambia de núcleo sin cambiar de pid).
- A EasyEffects se le habla por su socket local
  (`$XDG_RUNTIME_DIR/EasyEffectsServer`, `load_preset:output:<nombre>`), sin
  lanzar procesos. Solo se envía cuando el preset deseado **cambia**.

## Comandos

```
audio-profile eq status            # familia actual, preset y por qué
audio-profile eq on | off          # activar/desactivar (eq.enabled)
audio-profile eq install [--force] # (re)generar los presets Atlas_* desde tu base
audio-profile eq why <archivo>     # qué familia daría una canción de MPD
audio-profile genre-lookup <artista>   # (interno) consulta en MusicBrainz
```

## Ajustes (`atlas.conf`)

| Clave | Por defecto | |
|---|---|---|
| `eq.enabled` | `yes` | |
| `eq.base_preset` | `Musica` | preset de EasyEffects del que se generan los demás y al que se vuelve |
| `eq.online_lookup` | `yes` | MusicBrainz para artistas sin género en la biblioteca |
| `eq.mpd` | (auto) | socket o `host:puerto` de MPD; auto = `$MPD_HOST`, `$XDG_RUNTIME_DIR/mpd/socket`, `127.0.0.1:6600` |
