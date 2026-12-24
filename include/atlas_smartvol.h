#ifndef ATLAS_SMARTVOL_H
#define ATLAS_SMARTVOL_H

/* Smart Volume: nivelador de la mezcla completa (sube lo flojo, baja lo
 * fuerte). En tarjetas con Smart Volume propio (Sound Blaster Z) actúa el
 * chip; en las demás, el de software: tres etapas de Atlas al final de los
 * presets Atlas_* de EasyEffects (compresor de subida, compresor de bajada y
 * limitador, de LSP), con números propios para no chocar con las tuyas. */

#include <stddef.h>
#include <json-glib/json-glib.h>

#define ATLAS_SV_UP      "compressor#90"
#define ATLAS_SV_DOWN    "compressor#91"
#define ATLAS_SV_LIMITER "limiter#90"
#define ATLAS_SV_HW_SWITCH "FX: Smart Volume Playback Switch"

typedef enum { ATLAS_SV_NORMAL = 0, ATLAS_SV_LOUD, ATLAS_SV_NIGHT } AtlasSvMode;
typedef enum { ATLAS_SV_ENGINE_HW = 0, ATLAS_SV_ENGINE_SW } AtlasSvEngine;

typedef struct {
    double threshold;   /* dBFS: nivel objetivo (las dos etapas) */
    double boost;       /* dB: lo máximo que sube lo flojo */
    double ratio_up;
    double ratio_down;
    double attack, release;   /* ms */
    double makeup;      /* dB tras la bajada */
    double ceiling;     /* dBFS: techo del limitador */
} AtlasSvParams;

/* --- puro, con pruebas --- */
int atlas_sv_mode_parse(const char *s);           /* -1 si no vale */
const char *atlas_sv_mode_name(int mode);          /* normal | loud | night */
void atlas_sv_params(int mode, int level, AtlasSvParams *p);
/* Añade/ajusta las tres etapas al final de la cadena (bypass según active).
 * 1 si cambió algo, 0 si ya estaba igual, -1 si no es un preset de salida. */
int atlas_sv_inject(JsonObject *output, const AtlasSvParams *p, int active);
int atlas_sv_inject_text(const char *json, const AtlasSvParams *p, int active, char **out);
int atlas_sv_is_game(const char *profile);

/* --- estado --- */
/* Motor según la salida actual de EasyEffects; card = tarjeta ALSA o -1. */
AtlasSvEngine atlas_sv_engine(int *card);
/* ¿Debe sonar ahora el de software? (activado, motor software, sin juego) */
int atlas_sv_software_active(const char *profile);
/* Parámetros de la configuración actual. */
void atlas_sv_current_params(AtlasSvParams *p);
/* Lleva las etapas a todos los presets Atlas_* (archivos). Nº de archivos cambiados. */
int atlas_sv_sync_files(void);
/* Preset de salida cargado ahora en EasyEffects (pregunta en vivo). 0 si contestó. */
int atlas_sv_loaded_preset(char *name, size_t n);
/* Ajusta en vivo el preset cargado. 0 si EasyEffects lo recibió. */
int atlas_sv_apply_live(const char *profile);

/* --- daemon --- */
void atlas_sv_preset_loaded(void);   /* EasyEffects acaba de cargar un preset */
/* Comprueba si hay que reajustar; ms hasta la próxima vez que quiere que lo llamen (0 = nada). */
int atlas_sv_tick(void);

int atlas_cmd_smartvol(int argc, char **argv);

#endif
