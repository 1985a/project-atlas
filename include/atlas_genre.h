#ifndef ATLAS_GENRE_H
#define ATLAS_GENRE_H

/*
 * Familias de género para el ecualizador automático (ver
 * docs/RFC-ecualizador-genero.md).
 *
 * Un mapa (`rules/genres.map`, y antes el del usuario en
 * ~/.config/audio-profile/genres.map) dice a qué familia pertenece cada
 * género escrito en las etiquetas:
 *
 *   # familia   patrones (comodines * ?, "_" = espacio)
 *   salsa       salsa* timba son_cubano
 *   retro16     ext:spc ext:vgm          extensión del archivo
 *   -           latin* other* *www*      "-" = la etiqueta no informa
 *
 * Los patrones se comparan con el género normalizado: minúsculas, sin
 * acentos, sin el «(17)» de ID3v1 y con la puntuación como espacios.
 * Gana la primera regla que coincide.
 *
 * Todo es puro (sin E/S salvo atlas_genre_map_load) para poder probarlo.
 */

#include <stddef.h>

/* Resultado de clasificar */
#define ATLAS_GENRE_FAMILY  1    /* una de nuestras familias (en out) */
#define ATLAS_GENRE_OTHER   0    /* informa, pero no es familia nuestra */
#define ATLAS_GENRE_NONE   -1    /* vacío o no informa (Latin, Other, webs...) */

#define ATLAS_GENRE_FAMILY_LEN 24
#define ATLAS_GENRE_PATTERN_LEN 64

typedef struct {
    char family[ATLAS_GENRE_FAMILY_LEN];     /* "-" = no informa */
    char pattern[ATLAS_GENRE_PATTERN_LEN];   /* normalizado; "ext:" = extensión */
} AtlasGenreRule;

typedef struct {
    AtlasGenreRule *rules;
    int n;
    int cap;
} AtlasGenreMap;

/* Añade las reglas del texto al final del mapa. 0 o -1 sin memoria. */
int atlas_genre_map_parse(AtlasGenreMap *m, const char *text);
/* Mapa del usuario y luego el de fábrica. 0 si cargó alguna regla. */
int atlas_genre_map_load(AtlasGenreMap *m);
void atlas_genre_map_free(AtlasGenreMap *m);

/* Minúsculas, sin acentos, sin «(nn)» inicial; lo que no es letra ni
 * número pasa a ser un espacio (sin repetir ni en los bordes). */
void atlas_genre_normalize(const char *in, char *out, size_t n);

/* Género de una etiqueta. Una etiqueta con varias partes ("Pop/Rock",
 * "Latin; Salsa") da la familia de la primera que informa. Los números
 * solos se leen como géneros ID3v1. */
int atlas_genre_classify(const AtlasGenreMap *m, const char *raw, char *out, size_t n);

/* Género por la ruta del archivo: primero la extensión (ext:), luego las
 * carpetas, de la más profunda a la más alta. El nombre del archivo no
 * cuenta (un título no es un género). */
int atlas_genre_from_path(const AtlasGenreMap *m, const char *path, char *out, size_t n);

/* Votación con la respuesta de MPD a `count <filtro> group genre`
 * ("Genre: X\nsongs: N\n..."). Gana una familia si reúne al menos la mitad
 * de las canciones con género que informa y al menos 2 canciones. */
int atlas_genre_vote(const AtlasGenreMap *m, const char *reply, char *out, size_t n);

#endif
