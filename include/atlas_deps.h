#ifndef ATLAS_DEPS_H
#define ATLAS_DEPS_H

/*
 * Programas que Atlas usa mientras funciona (EasyEffects y sus complementos,
 * amixer, curl...): cuáles faltan y cómo instalarlos. También los avisos de
 * escritorio y abrir una terminal, que usan varios módulos.
 *
 *   audio-profile deps [status|install [--terminal]|notify]
 */

typedef struct {
    const char *package;   /* nombre en Arch Linux */
    const char *command;   /* ejecutable que lo delata, o NULL */
    const char *lv2;       /* carpeta de plugins LV2 que lo delata, o NULL */
    const char *why;       /* para qué sirve (N_) */
} AtlasDep;

/* Los que faltan; nº de elementos escritos en out. */
int atlas_deps_missing(const AtlasDep *out[], int max);

/* Aviso de escritorio (nada si watch.notify=no). */
void atlas_notify(const char *icon, const char *title, const char *body);
/* Abre una terminal que ejecuta esta CLI con args (termina en NULL). 0 si se abrió. */
int atlas_open_terminal(const char *const args[]);

typedef enum { ATLAS_DISPLAY_NONE = 0, ATLAS_DISPLAY_KNOWN, ATLAS_DISPLAY_FOUND } AtlasDisplay;
/* Deja WAYLAND_DISPLAY o DISPLAY en el entorno. El servicio puede arrancar sin
 * ellas (el escritorio no se las pasó a systemd): entonces se toman de systemd
 * o del socket del compositor que conteste (FOUND: systemd no la conoce). */
AtlasDisplay atlas_display_ensure(void);

/* Daemon, una vez por sesión: avisa si falta algo (en otro proceso). */
void atlas_deps_watch(const char *self_exe);

int atlas_cmd_deps(int argc, char **argv);

#endif
