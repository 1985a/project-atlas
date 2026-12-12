#ifndef ATLAS_SPEAKERS_H
#define ATLAS_SPEAKERS_H

/*
 * Asistente de altavoces 5.1: ruido rosa por cada altavoz y nivel de cada
 * grupo respecto a los frontales (controles Surround / Center / LFE de la
 * tarjeta, guardados en tu base de volumen).
 *
 *   audio-profile speakers test <fl|fr|fc|lfe|rl|rr|all> [segundos]
 *   audio-profile speakers sweep            barrido 40-250 Hz (paso al subwoofer)
 *   audio-profile speakers level [rear|center|lfe <dB>]
 */

#include <stddef.h>

#define ATLAS_SPK_CHANNELS 6       /* FL FR FC LFE RL RR, el orden del archivo */
#define ATLAS_SPK_RATE 48000
#define ATLAS_SPK_LEVEL_MIN -12.0
#define ATLAS_SPK_LEVEL_MAX 6.0

/* Índice del canal ("fl", "lfe"...); -1 si no existe. */
int atlas_spk_channel(const char *name);
const char *atlas_spk_channel_label(int ch);
/* Ruido rosa en banda [lo, hi] Hz en el canal ch (los demás en silencio), con
 * rampas de 50 ms. rms_dbfs: nivel eficaz del canal. buf: frames x 6 s16. */
void atlas_spk_noise(short *buf, int frames, int ch, double lo_hz, double hi_hz, double rms_dbfs, unsigned seed);
/* Barrido logarítmico f0 -> f1 en los canales de la máscara (bit = canal). */
void atlas_spk_sweep(short *buf, int frames, unsigned mask, double f0, double f1, double peak_dbfs);
/* Grupo de nivel ("rear", "center", "lfe") -> control ALSA; NULL si no existe. */
const char *atlas_spk_group_control(const char *group);
/* "[5.00dB]" de una salida de amixer -> dB del primer canal; 0 si lo encontró. */
int atlas_spk_parse_db(const char *amixer_out, double *db);

int atlas_cmd_speakers(int argc, char **argv);

#endif
