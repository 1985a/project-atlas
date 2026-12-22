#ifndef ATLAS_RT_H
#define ATLAS_RT_H

/*
 * Audio en tiempo real y micrófono (22-12-2026).
 *
 * Un programa que procesa audio sin prioridad de tiempo real (SCHED_FIFO/RR
 * en su hilo de audio) se entrecorta en cuanto el equipo trabaja pesado: la
 * música y la voz del micrófono en una llamada. Pasó con un
 * /etc/pipewire/client.conf de 2021 que no cargaba libpipewire-module-rt:
 * EasyEffects y MPD iban con prioridad normal.
 *
 * Qué proceso cuenta: los clientes nativos de PipeWire (EasyEffects, MPD,
 * juegos SDL, mpv) y los que usan el plugin ALSA procesan el audio en su
 * propio hilo; los que hablan el protocolo de PulseAudio (navegadores) lo
 * dejan en pipewire-pulse, así que se mira ese.
 *
 * Micrófono: un preset de entrada de EasyEffects demasiado agresivo borra
 * las partes suaves de la voz (DeepFilterNet con límite de atenuación alto,
 * puerta de ruido con umbral alto) y la otra parte oye cortes; un micrófono
 * USB con la ganancia al máximo satura.
 */

#include <stddef.h>

#define ATLAS_RT_MAX_USERS 24

typedef struct {
    char binary[96];     /* programa que usa el audio */
    char via[32];        /* proceso que hace el trabajo en tiempo real ("" = el propio) */
    int pid;             /* pid del proceso que se mira */
    int mic;             /* graba del micrófono */
    int rt;              /* 1 = tiempo real, 0 = no, -1 = no se pudo mirar */
    int rt_prio;
} AtlasRtUser;

/* ------------------------------------------------------------- puras */

/* Línea de /proc/<pid>/task/<tid>/stat: 1 si el hilo es SCHED_FIFO o
 * SCHED_RR (prioridad en *prio), 0 si no, -1 si no se entiende. */
int atlas_rt_stat_is_rt(const char *stat, int *prio);
/* Archivo de configuración completo de PipeWire (client.conf...): 1 si no
 * carga libpipewire-module-rt (sin contar líneas comentadas). */
int atlas_rt_conf_lacks_rt(const char *conf);
/* Preset de entrada de EasyEffects (JSON): número de problemas que borran
 * la voz; detail los explica, fix dice qué cambiar. -1 si no es válido. */
int atlas_rt_mic_preset_check(const char *json, char *detail, size_t dn, char *fix, size_t fn);
/* Avisos de «Underrun detected» de DeepFilterNet que merecen aviso. */
int atlas_rt_dfn_underruns_bad(int count_7d);

/* --------------------------------------------------------- con E/S */

/* 1/0/-1 como AtlasRtUser.rt */
int atlas_rt_process_is_rt(int pid, int *prio);
/* Programas que usan el audio ahora (lo que suena, lo que graba del
 * micrófono, EasyEffects y PipeWire), con su estado de tiempo real. */
int atlas_rt_users(AtlasRtUser *out, int max);
/* Configuraciones completas de PipeWire que no cargan el módulo de tiempo
 * real, separadas por espacios ("" si ninguna). */
void atlas_rt_stale_confs(char *list, size_t n);
/* Cómo activarlo, según la causa probable. */
void atlas_rt_fix_hint(const char *stale, char *fix, size_t n);
/* Daemon: avisa una vez por programa si usa audio sin tiempo real. */
void atlas_rt_watch(void);

#endif
