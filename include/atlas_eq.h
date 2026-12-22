#ifndef ATLAS_EQ_H
#define ATLAS_EQ_H

/*
 * Ecualizador según lo que suena (ver docs/RFC-ecualizador-genero.md).
 *
 * Atlas decide la familia (salsa, rock, retro8...) y EasyEffects aplica el
 * preset. Los presets Atlas_* se generan a partir del preset base del
 * usuario (eq.base_preset) con las curvas de presets/eq/families.conf:
 * mismos efectos, solo otras ganancias del ecualizador, para que el cambio
 * no corte el sonido (medido: otro encadenado de efectos = ~21 ms de
 * silencio; mismo encadenado = 0 ms). El volumen percibido se iguala.
 *
 * A EasyEffects se le habla por su socket local
 * ($XDG_RUNTIME_DIR/EasyEffectsServer, "load_preset:output:<nombre>"), y
 * solo cuando el preset deseado cambia.
 */

#include <json-glib/json-glib.h>
#include <stddef.h>

#include "atlas_auto.h"
#include "atlas_tune.h"

#define ATLAS_EQ_MAX_FAMILIES 32
#define ATLAS_EQ_MAX_POINTS   24
#define ATLAS_EQ_BAND_LIMIT_DB 12.0   /* ninguna banda pasa de ±12 dB */
/* Tu base con la corrección de sala o auriculares (atlas_tune): ocupa el
 * lugar de la base mientras haya corrección en el modo de salida actual. */
#define ATLAS_EQ_CORRECTED "Atlas_Corregido"

typedef struct {
    char family[24];
    char preset[64];
    int flat;                         /* 1 = ecualizador plano */
    int npoints;
    double hz[ATLAS_EQ_MAX_POINTS];   /* crecientes */
    double db[ATLAS_EQ_MAX_POINTS];   /* relativos a la base */
} AtlasEqFamily;

/* De dónde sale la familia según el programa que suena */
#define ATLAS_EQ_SRC_NONE  0
#define ATLAS_EQ_SRC_MPD   1
#define ATLAS_EQ_SRC_RETRO 2

/* ---------------------------------------------------------- puras */

/* Añade familias del texto a partir de out[have]; una familia que ya
 * está no se repite (el usuario se lee antes). Devuelve el total. */
int atlas_eq_families_parse(const char *text, AtlasEqFamily *out, int max, int have);
/* Preset de la familia, o base si no hay familia o no se conoce. */
const char *atlas_eq_preset_for(const AtlasEqFamily *f, int n, const char *family, const char *base);
/* Ganancia de la curva en hz (interpolación logarítmica). */
double atlas_eq_curve_at(const AtlasEqFamily *f, double hz);
/* Respuesta (dB) en f de una campana RBJ (Audio EQ Cookbook) a 48 kHz. */
double atlas_eq_peaking_db(double f0, double gain_db, double q, double f);
/* Nivel percibido (dB) de un ecualizador de campanas con ruido rosa y
 * ponderación A: sirve para igualar el volumen entre presets. */
double atlas_eq_level_db(const double *hz, const double *gain, const double *q, int n);
/* Preset de la familia a partir del JSON del preset base, con la
 * corrección corr sumada (NULL = sin corrección; su balance se suma al
 * del ecualizador). *out (free) y *comp_db (ganancia de salida aplicada).
 * 0 o -1 (out = NULL). */
int atlas_eq_build_preset(const char *base_json, const AtlasEqFamily *f, const AtlasTuneCorrection *corr,
                          char **out, double *comp_db);
/* Preset para lo que suena sin familia (o NULL = no tocar EasyEffects):
 * el easyeffects_preset del perfil si lo tiene; si lo cargado lo puso
 * Atlas (una familia, la base o la base corregida) y no es ya effective
 * (la base que toca ahora), effective; si lo eligió el usuario, nada. */
const char *atlas_eq_neutral_preset(const AtlasEqFamily *f, int n, const char *loaded, const char *base,
                                    const char *effective, const char *profile_preset);
/* Qué mirar según el perfil ganador y el programa. */
int atlas_eq_source_kind(const char *profile, const AtlasAutoStream *st);

/* ------------------------------------------------------- con E/S */

/* Familias del usuario y de fábrica. */
int atlas_eq_families_load(AtlasEqFamily *out, int max);
/* Genera los presets Atlas_* en la carpeta de EasyEffects. force=0: solo
 * si faltan o tu preset base es más nuevo (respeta lo que retoques en
 * EasyEffects). Devuelve cuántos escribió, -1 si no hay preset base. */
int atlas_eq_install(int force, int verbose);
/* Texto de un preset de salida de EasyEffects (free), o NULL. */
char *atlas_eq_read_preset(const char *name);
/* Tu preset base según la salida: eq.base_preset con altavoces y
 * eq.headphones_base con auriculares (la de altavoces compensa los
 * altavoces: en unos auriculares sobran sus graves y medios). */
const char *atlas_eq_base_name(void);
/* ¿Es una de las dos bases (o la corregida)? Las carga Atlas, no el usuario. */
int atlas_eq_is_base(const char *preset);
/* La base que toca ahora: ATLAS_EQ_CORRECTED si hay corrección para el
 * modo de salida actual, si no atlas_eq_base_name(). */
const char *atlas_eq_effective_base(void);
/* La corrección o el modo de salida cambiaron: regenera todos los presets
 * y recarga en EasyEffects el que suena. Presets escritos o -1. */
int atlas_eq_correction_changed(int verbose);

/* Daemon: el modo automático avisa del ganador estable (o NULL si nada
 * suena); MPD avisa del cambio de canción. */
void atlas_eq_update(const char *profile, const AtlasAutoStream *winner);
void atlas_eq_on_mpd_change(int mask);
/* ¿Hay que vigilar MPD (lo que gana es MPD y el ecualizador está activo)? */
int atlas_eq_wants_mpd(void);

/* Requisito: EasyEffects (paquete easyeffects). */
#define ATLAS_EE_MISSING 0
#define ATLAS_EE_CLOSED  1
#define ATLAS_EE_RUNNING 2
#define ATLAS_EE_STUCK   3   /* el socket existe, pero no contesta (hilo principal bloqueado) */
int atlas_eq_easyeffects_state(void);
const char *atlas_eq_easyeffects_text(int state);

int atlas_cmd_eq(int argc, char **argv);

#endif
