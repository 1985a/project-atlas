#ifndef ATLAS_SILENCE_H
#define ATLAS_SILENCE_H

/*
 * Sonido real en la salida: detecta el «chip mudo».
 *
 * La sonda hw_ptr (atlas_probe) demuestra que la tarjeta consume muestras,
 * no que salga sonido. El 13-12-2026 la Sound Blaster Z volvió de la VM
 * (passthrough PCI) con el DSP «running» y hw_ptr avanzando, pero sacando
 * silencio digital: Atlas decía «todo bien» y no se oía nada.
 *
 * Las tarjetas Creative tienen una captura «What U Hear» que devuelve lo
 * que sale del DSP. Si con un tono de prueba suave dirigido a la tarjeta
 * esa captura sigue siendo cero exacto, el chip está mudo. El arreglo es
 * soltar el driver, hacer un reset de bus PCI y volver a cargarlo
 * (`audio-profile card-reset`, que pide la contraseña con pkexec en una
 * terminal; el ayudante root es data/root/atlas-card-reset).
 *
 * Tarjetas sin What U Hear: el resultado es «no medible», nunca un fallo.
 */

#include <stddef.h>

#include "atlas_audio.h"

typedef struct {
    size_t samples;     /* muestras leídas (todas las canales) */
    size_t nonzero;     /* muestras distintas de cero */
    int peak;           /* |muestra| máxima, 0..32768 */
} AtlasLevelStats;

typedef enum {
    ATLAS_OUT_SOUND = 0,        /* sale señal por la tarjeta */
    ATLAS_OUT_MUTE_CHIP,        /* el tono de prueba no sale: chip mudo */
    ATLAS_OUT_QUIET,            /* silencio, pero nada que lo confirme (sin tono) */
    ATLAS_OUT_VOLUME_ZERO,      /* en mute o con el volumen casi a 0 */
    ATLAS_OUT_UNMEASURABLE      /* sin What U Hear, ocupada o sin sink ALSA */
} AtlasOutputVerdict;

typedef struct {
    AtlasOutputVerdict verdict;
    int card;                   /* -1 si no hay */
    int device;                 /* PCM de captura What U Hear */
    int tone_used;
    double peak_dbfs;           /* ATLAS_DBFS_FLOOR si silencio exacto */
    char pci[32];               /* 0000:27:00.0 */
    char sink[ATLAS_NAME];
    char detail[256];
} AtlasOutputCheck;

#define ATLAS_DBFS_FLOOR (-200.0)

/* --- funciones puras (pruebas) --- */
void atlas_level_stats(const short *buf, size_t samples, AtlasLevelStats *st);
void atlas_level_merge(AtlasLevelStats *acc, const AtlasLevelStats *add);
double atlas_level_dbfs(int peak);
/* 1 si el texto de /proc/asound/cardN/pcmXc/info es un What U Hear */
int atlas_loopback_info_matches(const char *info_text);
/* 1 si s es una dirección PCI dddd:bb:dd.f en minúsculas */
int atlas_pci_address_valid(const char *s);
AtlasOutputVerdict atlas_output_verdict(const AtlasLevelStats *passive, int tone_played,
                                        const AtlasLevelStats *with_tone);
/* 1 si el nodo está en mute o con todos los canales por debajo del 10 % (-60 dB) */
int atlas_volume_inaudible(const AtlasNode *n);
const char *atlas_output_verdict_name(AtlasOutputVerdict v);

/* --- sistema (respeta ATLAS_PROC_ROOT / ATLAS_SYS_ROOT) --- */
/* Dispositivo de captura What U Hear de la tarjeta, o -1. */
int atlas_loopback_device(int card);
/* Dirección PCI de la tarjeta ALSA (de /sys/class/sound/cardN/device). */
int atlas_card_pci_address(int card, char *out, size_t n);

/* Mide la salida del sink por defecto. allow_tone: si hay silencio, envía un
 * tono de -70 dBFS a la tarjeta para confirmar si el chip está mudo. */
int atlas_output_check(int allow_tone, AtlasOutputCheck *r);

int atlas_cmd_card_check(int argc, char **argv);
int atlas_cmd_card_reset(int argc, char **argv);

/* Daemon: la tarjeta acaba de volver (passthrough, recarga del driver).
 * Lanza `card-check --auto` en otro proceso; no espera. */
void atlas_silence_after_card_return(const char *self_exe);

#endif
