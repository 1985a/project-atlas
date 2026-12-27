#ifndef ATLAS_AUTO_H
#define ATLAS_AUTO_H

/*
 * Perfiles automáticos según lo que suena.
 *
 * Reglas (primera coincidencia por stream; el usuario primero):
 *   ~/.config/audio-profile/auto.rules
 *   <data>/rules/auto.rules
 *
 *   # perfil      condiciones (todas deben cumplirse)
 *   retro         binary=retroarch
 *   fps           steam=1172470
 *   gaming        steam=*
 *   video         binary=brave title~YouTube
 *
 * Condiciones: binary=<glob>  app~<texto>  media~<texto>  role=<rol>
 *              title~<texto> (ventana en Sway o MPRIS en reproducción)
 *              url~<texto> (MPRIS)  steam=<appid|*>  genre=<racing|fps|adventure|gaming>
 *
 * Entre varios streams gana el perfil con mayor "priority".
 */

#include <json-glib/json-glib.h>

#define ATLAS_AUTO_MAX_STREAMS 32

typedef struct {
    char binary[96];
    char app[128];
    char media[160];
    char role[32];
    char title[256];
    int pid;
    int corked;
    char steam_appid[24];
    char genre[16];         /* clase del juego de Steam (racing/fps/adventure/gaming) */
    char url[256];          /* URL publicada por MPRIS (si el reproductor la da) */
    char mpris[256];        /* títulos MPRIS en reproducción del mismo proceso */
    char profile[64];       /* perfil elegido por las reglas ("" = ninguno) */
    char rule[256];
    int index;              /* sink-input de PulseAudio (para bajarle el volumen) */
    int volume;             /* volumen del stream en % (el del primer canal) */
} AtlasAutoStream;

typedef struct {
    int enabled;
    int manual_lock;
    char lock_winner[64];   /* lo que el automático habría elegido al fijar el perfil a mano */
    char current[64];
    char reason[256];
    char updated[64];
} AtlasAutoState;

int atlas_auto_state_load(AtlasAutoState *s);
int atlas_auto_state_save(const AtlasAutoState *s);
void atlas_auto_mark_manual(const char *profile);
/* Elección manual temporal: se suelta cuando cambia lo que suena, es decir,
 * cuando el automático elegiría algo distinto de lo que elegía al fijarla. */
int atlas_auto_should_release(const AtlasAutoState *s, const char *winner);
/* "auto" | "auto-paused" | "manual" */
const char *atlas_auto_mode(const AtlasAutoState *s);

/* Coincidencia de una regla con un stream (pura, para pruebas). */
int atlas_auto_rule_matches(const char *conds, const AtlasAutoStream *st);

int atlas_auto_streams(AtlasAutoStream *out, int max);

/* --- modo noche por horario y bajar la música (puras, con pruebas) --- */
/* "23:30" -> minutos desde medianoche; -1 si no es válido. */
int atlas_hhmm_parse(const char *s);
/* ¿now está dentro de [start, end)? Cruza la medianoche si start > end. */
int atlas_night_window(int now_min, int start_min, int end_min);
/* Los juegos conservan su perfil de noche; el resto pasa a "night". */
int atlas_night_replaces(const char *profile);
/* ¿Este stream es una voz que debe bajar la música? (vídeo o llamada que suena) */
int atlas_duck_is_voice(const AtlasAutoStream *s, const char *music_apps, const char *call_apps);
/* ¿Es la música que se baja? */
int atlas_duck_is_music(const AtlasAutoStream *s, const char *music_apps);
/* ¿Es una llamada (rol phone/communication o programa de llamadas)? */
int atlas_duck_is_call(const AtlasAutoStream *s, const char *music_apps, const char *call_apps);
/* ¿Es un juego (rol game, Steam o perfil de juego según las reglas)? */
int atlas_duck_is_game(const AtlasAutoStream *s);
/* ¿Baja la música? Un vídeo o una llamada; un juego, si with_games. */
int atlas_duck_covers_music(const AtlasAutoStream *s, const char *music_apps, const char *call_apps, int with_games);
/* ¿Esta captura de micrófono es una llamada? (navegador o app de llamadas) */
int atlas_duck_capture_is_call(const char *binary, const char *mic_apps, const char *call_apps);
/* ¿Hay que bajar este stream? Música: con vídeo o llamada; juego: solo con
 * llamada y si games. */
int atlas_duck_should_lower(const AtlasAutoStream *s, const char *music_apps, int voice, int call, int games);
/* --- detector de voz de las llamadas (puro, con pruebas) ---
 * Bloques de 100 ms del sonido de la llamada: alguien habla si hay sonido
 * por encima del umbral durante ATTACK bloques seguidos; deja de hablar tras
 * HOLD ms de silencio. Meet en silencio da unos -90 dBFS; una voz, -40 a -15. */
#define ATLAS_VAD_THRESHOLD_DB  -50.0
#define ATLAS_VAD_ATTACK_BLOCKS 2
#define ATLAS_VAD_HOLD_MS       4000
typedef struct {
    int voice;
    int loud;
    long long last_loud;
} AtlasVad;
double atlas_vad_dbfs(const short *s, int n);
/* 1 si cambió voice */
int atlas_vad_feed(AtlasVad *v, double dbfs, long long now_ms);
int atlas_vad_expire(AtlasVad *v, long long now_ms);

/* Daemon: lo que suena de la llamada abierta (sink-inputs a escuchar) y lo
 * que dice el detector (-1 sin detector, 0 silencio, 1 voz). */
int atlas_duck_call_streams(int *out, int max);
void atlas_duck_set_voice(int voice);
/* Cambios de volumen suaves: punto de la curva (puro, con pruebas) y paso
 * que da el daemon cada ATLAS_DUCK_FADE_STEP_MS mientras atlas_duck_fading(). */
#define ATLAS_DUCK_FADE_STEP_MS 80
int atlas_duck_fade_value(int from, int to, long long elapsed_ms, int dur_ms);
int atlas_duck_fading(void);
int atlas_duck_fade_step(void);   /* 1 si queda alguno a medias */
/* Devuelve su volumen a todo lo bajado (al cerrar el daemon). */
void atlas_duck_restore_all(void);

/* Volumen bajado: pct % de lo que se oía (amplitud; pactl es cúbico), mínimo 1. */
int atlas_duck_volume(int original, int pct);
/* Evalúa y devuelve el perfil ganador ("" si no hay streams). */
int atlas_auto_evaluate(AtlasAutoStream *streams, int n, char *winner, size_t wn,
                        char *reason, size_t rn);
int atlas_auto_assign(const char *profile, const char *conds);

/* Pasada del daemon: aplica el perfil si cambió el ganador (con histéresis
 * de 3 s). Devuelve en cuántos ms conviene volver a mirar para confirmar un
 * cambio que aún no se ha aplicado, o 0 si no hace falta. */
int atlas_auto_tick(void);

int atlas_cmd_auto(int argc, char **argv);
int atlas_cmd_duck(int argc, char **argv);
int atlas_cmd_night(int argc, char **argv);

/* Aplica un perfil por id. by_auto=1 no activa el bloqueo manual. */
int atlas_apply_profile_id(const char *id, int by_auto);

#endif
