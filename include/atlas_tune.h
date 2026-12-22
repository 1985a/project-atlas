#ifndef ATLAS_TUNE_H
#define ATLAS_TUNE_H

/*
 * Corrección según dónde escuchas. Se suma a los presets de EasyEffects que
 * genera Atlas (atlas_eq) y a una copia corregida de tu preset base
 * (Atlas_Corregido), que ocupa el lugar de la base mientras haya corrección.
 *
 *   Altavoces   - sala: cortes en las notas graves que retumban en tu
 *                 habitación (prueba de oído, sin micrófono) y balance
 *                 izquierda/derecha para centrar la imagen.
 *   Auriculares - corrección de AutoEq: mediciones de laboratorio publicadas
 *                 (oratory1990, crinacle, Rtings...) hacia la curva Harman;
 *                 si hay varias del mismo modelo se promedian.
 *
 *                 presets/eq/auriculares/ trae algunas ya hechas, sin
 *                 internet: modelos concretos y dos genéricas (la mitad de
 *                 la corrección típica de 80 auriculares medidos).
 *
 * Solo vale la del modo de salida actual (atlas_output): al cambiar de
 * altavoces a auriculares, Atlas regenera los presets con la otra.
 *
 * Configuración (atlas.conf): tune.room ("63:-4 100:-3"), tune.balance
 * (-50..50, el balance del ecualizador de EasyEffects) y tune.headphones
 * (modelo). La curva de auriculares vive en <config>/headphones-eq.txt.
 */

#include <stddef.h>

#include <json-glib/json-glib.h>

#define ATLAS_TUNE_MAX_CUTS      8
#define ATLAS_TUNE_MAX_POINTS    256
#define ATLAS_TUNE_CUT_Q         3.0     /* ~media octava: una nota, no la zona entera */
#define ATLAS_TUNE_CUT_MIN_HZ    20.0
#define ATLAS_TUNE_CUT_MAX_HZ    300.0   /* los modos de sala que se oyen son graves */
#define ATLAS_TUNE_CUT_MIN_DB    -9.0
#define ATLAS_TUNE_BALANCE_MAX   50.0    /* EasyEffects: 50 = unos 10 dB de diferencia */
#define ATLAS_TUNE_SOURCES_MAX   4       /* mediciones que se promedian por modelo */

typedef struct {
    int ncuts;
    double cut_hz[ATLAS_TUNE_MAX_CUTS];
    double cut_db[ATLAS_TUNE_MAX_CUTS];   /* negativos */
    int npoints;                           /* curva de auriculares (0 = ninguna) */
    double hz[ATLAS_TUNE_MAX_POINTS];      /* crecientes */
    double db[ATLAS_TUNE_MAX_POINTS];
    double balance;                        /* -50..50; 0 = centro */
    int crossfeed;                         /* auriculares: mezcla un poco cada canal en el otro */
} AtlasTuneCorrection;

/* Una línea del índice de AutoEq (results/INDEX.md). */
typedef struct {
    char name[128];     /* "Sennheiser HD 600" */
    char path[256];     /* "oratory1990/over-ear/Sennheiser%20HD%20600" (codificada) */
    char source[64];    /* "oratory1990" */
} AtlasTuneEntry;

/* ---------------------------------------------------------- puras */

/* Cortes de sala "63:-4 100:-3" (o "" / "off" = ninguno). 0 si es válido;
 * -1 si algún punto está mal (Hz fuera de 20-300, dB fuera de -9..-0.5,
 * más de ATLAS_TUNE_MAX_CUTS o frecuencias repetidas). */
int atlas_tune_room_parse(const char *text, AtlasTuneCorrection *c);
/* Los cortes otra vez como texto ("63:-4 100:-3"; "" si no hay). */
void atlas_tune_room_format(const AtlasTuneCorrection *c, char *buf, size_t n);
/* Balance de texto: 0 y el valor recortado a ±ATLAS_TUNE_BALANCE_MAX, o -1. */
int atlas_tune_balance_parse(const char *text, double *out);
/* Curva "GraphicEQ: 20 -0.2; 21 -0.2; ..." (formato de AutoEq y Wavelet).
 * Devuelve cuántos puntos leyó (>= 2) o -1. */
int atlas_tune_graphic_parse(const char *text, double *hz, double *db, int max);
/* La curva como línea GraphicEQ (con salto de línea final). */
int atlas_tune_graphic_format(const double *hz, const double *db, int n, char *buf, size_t bn);
/* Campo de la cabecera de un archivo de curva («# modelo: X»): 0 si está. */
int atlas_tune_header(const char *text, const char *field, char *out, size_t n);
/* Valor de una curva en f (interpolación logarítmica; fuera, el extremo). */
double atlas_tune_curve_at(const double *hz, const double *db, int n, double f);
/* Promedio de k curvas sobre la rejilla de la primera (out_db: n[0]). */
void atlas_tune_average(const double *const *hz, const double *const *db, const int *n, int k, double *out_db);
/* Resta el nivel medio entre 100 Hz y 10 kHz: la corrección queda centrada
 * en 0 dB (el volumen lo iguala luego el preset). */
void atlas_tune_normalize(const double *hz, double *db, int n);
/* Corrección total en f: curva + cortes de sala. */
double atlas_tune_at(const AtlasTuneCorrection *c, double hz);
/* ¿Cambia algo? (cortes, curva o balance) */
int atlas_tune_active(const AtlasTuneCorrection *c);

/* Una línea del índice; 0 si es una entrada válida. */
int atlas_tune_index_line(const char *line, AtlasTuneEntry *e);
/* Parecido entre lo que escribió el usuario y un modelo: 0 = nada; más
 * alto = mejor. Tolera mayúsculas, espacios, guiones y una o dos letras
 * cambiadas ("sennhieser hd600"). */
int atlas_tune_name_score(const char *query, const char *name);
/* Orden de confianza de cada laboratorio (menor = antes). */
int atlas_tune_source_rank(const char *source);
/* ¿Hay graves reforzados dos veces? X-Bass de la tarjeta (valor del
 * control, "on"/"off") y un refuerzo de graves activo en el preset de
 * EasyEffects. 1 = sí (what = qué efecto de EasyEffects), 0 = no. */
/* Crossover de la Sound Blaster Z (driver ca0132): valor v = (v+1) x 10 Hz. */
int atlas_tune_xover_hz(long value);
/* ¿Actúa X-Bass? El driver lo apaga con altavoces en configuraciones con
 * LFE (5.1/7.1); solo vale con auriculares o con altavoces 2.0/4.0. */
int atlas_tune_xbass_effective(const char *xbass_switch, const char *output_select, const char *channel_cfg);
/* Gestión de graves con altavoces: 0 bien (o no aplica), 1 aviso con el
 * motivo en what. Valores tal cual de la tarjeta (nombres de los enum). */
int atlas_tune_bass_management(const char *output_select, const char *channel_cfg, const char *full_front,
                               const char *redirect, long xover, long xbass_xover, char *what, size_t n);
int atlas_tune_bass_stacked(const char *xbass_switch, const char *preset_json, char *what, size_t n);

/* ------------------------------------------------------- con E/S */

/* Corrección del modo de salida actual. Devuelve atlas_tune_active(). */
int atlas_tune_load(AtlasTuneCorrection *c);
/* ¿Hay corrección guardada para algún modo? (para no regenerar en balde) */
int atlas_tune_configured(void);

int atlas_cmd_tune_crossfeed(int argc, char **argv);
int atlas_cmd_tune_room(int argc, char **argv);
int atlas_cmd_tune_balance(int argc, char **argv);
int atlas_cmd_tune_headphones(int argc, char **argv);
/* Para `eq status`: añade la corrección al JSON (b) o la imprime (b = NULL). */
void atlas_tune_status(JsonBuilder *b);

#endif
