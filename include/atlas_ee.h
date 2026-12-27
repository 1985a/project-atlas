#ifndef ATLAS_EE_H
#define ATLAS_EE_H

/*
 * EasyEffects visto desde Atlas: arrancarlo bien, vigilar que responda y
 * tocar su configuración (salida y aplicaciones excluidas).
 *
 *   audio-profile ee [status|check [--repair]|restart|autostart on|off|launcher on|off]
 *   audio-profile surround [status|on|off|add <programa>|remove <programa>]
 *   audio-profile upmix [status|on|off]
 *
 * EasyEffects guarda su configuración (db/easyeffectsrc) desde memoria cada
 * 30 s: para cambiarla hay que pararlo, editar y volver a arrancarlo.
 */

#include <stddef.h>

#include "atlas_output.h"

#define ATLAS_EE_UNIT "atlas-easyeffects.service"
#define ATLAS_UPMIX_UNIT "atlas-upmix.service"
#define ATLAS_UPMIX_SINK "atlas_upmix"
/* programas que van directos a la tarjeta (5.1 de verdad) */
/* vídeo y juegos: Wine/Proton (casi todos los juegos de Steam) y los camiones nativos */
#define ATLAS_SURROUND_APPS_DEFAULT "mpv,vlc,celluloid,haruna,kodi,totem,smplayer,mplayer,showtime," \
    "wine64-preloader,wine-preloader,amtrucks,eurotrucks2"

/* --- funciones puras (con pruebas) --- */
/* Valor de group/key en un archivo INI de KConfig; 0 si existe. */
int atlas_ini_get(const char *text, const char *group, const char *key, char *out, size_t n);
/* Copia del texto con group/key = value (crea grupo o clave si faltan); free(). */
char *atlas_ini_set(const char *text, const char *group, const char *key, const char *value);
/* Listas separadas por comas (StringList de KConfig). */
int atlas_list_has(const char *list, const char *item);
int atlas_list_add(char *list, size_t n, const char *item);      /* 1 si cambió */
int atlas_list_remove(char *list, size_t n, const char *item);   /* 1 si cambió */

typedef enum { ATLAS_EE_LEAVE = 0, ATLAS_EE_OPEN, ATLAS_EE_REOPEN } AtlasEeAction;
/* Qué hacer con EasyEffects según su estado (ATLAS_EE_*). starting: el proceso
 * existe pero aún no atiende. needed: algo de Atlas lo usa y ee.keep_open=yes. */
AtlasEeAction atlas_ee_action(int state, int starting, int needed);

/* --- con efectos --- */
int atlas_ee_restart(void);
/* Lee una clave de la configuración de EasyEffects (easyeffectsrc). */
int atlas_ee_config_get(const char *group, const char *key, char *out, size_t n);
/* Pasada del daemon: lanza en segundo plano `ee check --repair` (no espera). */
void atlas_ee_watchdog(const char *self_exe);
/* 5.1 directo: añade los juegos nuevos (en otro proceso, cada 10 s) */
void atlas_surround_watch(const char *self_exe);
/* El modo de salida cambió: con auriculares todo pasa por EasyEffects (ahí
 * está su corrección y la tarjeta queda en estéreo); con altavoces, los
 * programas de la lista vuelven a ir directos. */
void atlas_surround_output_changed(AtlasOutputMode m);
/* El modo de salida cambió: la mezcla a 5 altavoces solo vale con altavoces. */
void atlas_upmix_output_changed(AtlasOutputMode m);

int atlas_cmd_ee(int argc, char **argv);
int atlas_cmd_surround(int argc, char **argv);
int atlas_cmd_upmix(int argc, char **argv);
/* Control desde el móvil: servicio atlas-remote y su clave de acceso. */
#define ATLAS_REMOTE_UNIT "atlas-remote.service"
int atlas_cmd_remote(int argc, char **argv);
/* Icono en la bandeja: servicio atlas-tray. */
#define ATLAS_TRAY_UNIT "atlas-tray.service"
int atlas_cmd_tray(int argc, char **argv);

#endif
