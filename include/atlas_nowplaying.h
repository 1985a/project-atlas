#ifndef ATLAS_NOWPLAYING_H
#define ATLAS_NOWPLAYING_H

/*
 * Qué familia suena ahora, para el ecualizador (atlas_eq).
 *
 * MPD (en este orden, para en el primero que acierta):
 *   extensión/carpetas de la ruta → etiqueta Genre → votación con el resto
 *   del artista en la biblioteca → votación con su carpeta → caché de
 *   internet (MusicBrainz, luego iTunes) → nada (preset base).
 * Emisoras de internet (URL sin duración; la ruta no dice nada):
 *   etiqueta Genre → género que anuncia su servidor (icy-genre) → artista
 *   de la canción («Artista - Título») en la biblioteca y en internet →
 *   nombre de la emisora → familia «radio», que siempre tiene preset.
 *   Se decide de nuevo con cada canción, no solo al cambiar de emisora.
 *   Las votaciones se guardan en memoria (tablas acotadas) y se olvidan si
 *   MPD avisa de que cambió la base de datos.
 *
 * Retro: núcleo de RetroArch cargado (/proc/<pid>/maps) o binario del
 *   emulador, según rules/retro.map; si el núcleo o emulador sirve para
 *   varias consolas, la extensión del juego (historial de RetroArch o
 *   línea de comandos).
 *
 * Internet nunca bloquea al daemon: `audio-profile genre-lookup <artista>`
 * va en un proceso aparte y deja el resultado en
 * ~/.cache/audio-profile/genres/ (válido 90 días; «no encontrado», 7 días;
 * los fallos de red no se guardan). Desactivable: eq.online_lookup=no.
 */

#include <stddef.h>

#include "atlas_genre.h"

/* Resultado */
#define ATLAS_NP_FAMILY   1     /* familia en fam */
#define ATLAS_NP_NONE     0     /* no se sabe: preset base */
#define ATLAS_NP_PENDING  2     /* esperando a internet (fam: la que valdría si no contesta, o "") */
#define ATLAS_NP_ERROR   -1     /* MPD no responde */
#define ATLAS_NP_MODERN   3     /* retro: consola de 32 bits o más («-» en retro.map) */

/* Familia de una emisora de la que no se sabe el género */
#define ATLAS_NP_RADIO    "radio"

/* ----------------------------------------------------------- puras */

/* ¿Es una emisora? URL de red y sin duración (una canción servida por HTTP
 * sí la tiene, y trae sus etiquetas). info = respuesta de currentsong. */
int atlas_np_is_radio(const char *info);
/* Artista del título que manda una emisora: «Artista - Canción». 0 si no
 * lo hay o si es el propio nombre de la emisora. */
int atlas_np_radio_artist(const char *title, const char *station, char *out, size_t n);
/* Familia en un texto libre («Salsa FM», «80s Pop Rock»): entero y luego
 * palabra a palabra. 1 = familia, 0 = nada. */
int atlas_np_text_family(const AtlasGenreMap *m, const char *text, char *fam, size_t n);
/* Lo mismo para el nombre de una emisora, sin contar las palabras corrientes
 * que también son un género («From the house» no es música house). */
int atlas_np_station_name_family(const AtlasGenreMap *m, const char *name, char *fam, size_t n);
/* Valor de icy-genre en unas cabeceras HTTP (con redirecciones, el último). */
int atlas_np_icy_genre(const char *headers, char *out, size_t n);

/* «Pete Tong, James Zabiela», «Bad Bunny x J Balvin», «A feat. B»:
 * el primer artista. 1 si había varios, 0 si out = in. */
int atlas_np_main_artist(const char *in, char *out, size_t n);
/* ¿Dice algo? Al menos una palabra de 3 letras tras normalizar
 * («::.R!V!.::» no; «Reggae», «ABBA» sí). */
int atlas_np_informative(const char *s);
/* Nombre de archivo de caché para un artista (seguro, [a-z0-9._-]). */
void atlas_np_cache_key(const char *artist, char *out, size_t n);
/* Familia a partir de las etiquetas de MusicBrainz (JSON de búsqueda de
 * artistas) o del género de iTunes. 1 = familia, 0 = nada útil, -1 = JSON
 * no válido o sin artista que se parezca (score < 90 en MusicBrainz). */
int atlas_np_classify_musicbrainz(const AtlasGenreMap *m, const char *json, char *fam, size_t n);
/* artist: solo vale un resultado con ese mismo nombre (NULL = el primero) */
int atlas_np_classify_itunes(const AtlasGenreMap *m, const char *json, const char *artist,
                             char *fam, size_t n);
/* Núcleo libretro en el texto de /proc/<pid>/maps ("" si no hay). */
int atlas_np_libretro_core(const char *maps, char *core, size_t n);
/* Familia retro por núcleo ("core"), binario ("bin") o extensión ("ext")
 * según el texto de retro.map. 1 = familia, 0 = no está, 2 = sirve para
 * varias consolas (hay que mirar la extensión del juego), 3 = consola
 * moderna («-»: PlayStation, Xbox...). */
int atlas_np_retro_rule(const char *map, const char *kind, const char *value, char *fam, size_t n);
/* Ruta del juego más reciente cargado con ese núcleo en un historial de
 * RetroArch (.lpl, JSON). "" si no aparece. */
int atlas_np_history_content(const char *lpl_json, const char *core, char *path, size_t n);

/* --------------------------------------------------------- con E/S */

/* Familia de la canción actual de MPD; why explica de dónde salió. */
int atlas_np_mpd_family(char *fam, size_t n, char *why, size_t wn);
/* Lo mismo para un archivo concreto de la biblioteca (para `eq why`). */
int atlas_np_mpd_file_family(const char *file, char *fam, size_t n, char *why, size_t wn);
/* Olvida votaciones y canción en memoria (cambió la base de datos). */
void atlas_np_forget(void);

/* ATLAS_NP_FAMILY (fam = retro8/retro16), ATLAS_NP_MODERN (consola de 32
 * bits o más) o ATLAS_NP_NONE. Guarda la última respuesta 30 s. */
int atlas_np_retro_family(int pid, const char *binary, const char *title,
                          char *fam, size_t n, char *why, size_t wn);

/* Daemon: no esperar a la red; lanza `<cli> genre-lookup` aparte. */
void atlas_np_set_background_lookups(const char *cli_path);

/* Conexión de espera con MPD para el daemon. idle_fd la abre si hace falta
 * y devuelve su fd (-1 si MPD no está); idle_handle lee lo que llegó y
 * devuelve la máscara ATLAS_MPD_* (o -1 si se cerró: hay que volver a
 * abrirla más tarde). */
int atlas_np_idle_fd(void);
int atlas_np_idle_handle(void);
int atlas_np_idle_is_open(void);
void atlas_np_idle_close(void);

int atlas_cmd_genre_lookup(int argc, char **argv);

#endif
