#define _GNU_SOURCE
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <glib.h>
#include <json-glib/json-glib.h>

#include "atlas.h"
#include "atlas_deps.h"
#include "atlas_i18n.h"

/* Todos están también en ARCH_DEPS (Makefile): lo comprueba tests/test_arch_deps.py */
static const AtlasDep deps[] = {
    { "easyeffects", "easyeffects", NULL, N_("ecualizador según lo que suena y Smart Volume por software") },
    { "lsp-plugins-lv2", NULL, "lsp-plugins.lv2", N_("ecualizador, compresor y limitador de EasyEffects") },
    { "mda.lv2", NULL, "mda.lv2", N_("refuerzo de graves de EasyEffects") },
    { "alsa-utils", "amixer", NULL, N_("controles de la tarjeta") },
    { "libpulse", "pactl", NULL, N_("volúmenes, salidas y perfiles") },
    { "libnotify", "notify-send", NULL, N_("avisos en el escritorio") },
    { "curl", "curl", NULL, N_("buscar el género de la música") },
};

/* ================================================================ común */

void atlas_notify(const char *icon, const char *title, const char *body)
{
    if (atlas_conf_bool("watch.notify") && atlas_have_cmd("notify-send"))
        atlas_runl(NULL, 3000, "notify-send", "-a", "Atlas Audio", "-i", icon, title, body, NULL);
}

static int socket_answers(const char *path)
{
    struct sockaddr_un sa = { .sun_family = AF_UNIX };
    int fd, ok;

    if (snprintf(sa.sun_path, sizeof(sa.sun_path), "%s", path) >= (int)sizeof(sa.sun_path))
        return 0;
    fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (fd < 0)
        return 0;
    ok = connect(fd, (struct sockaddr *)&sa, sizeof(sa)) == 0;
    close(fd);
    return ok;
}

static int display_known(void)
{
    const char *w = getenv("WAYLAND_DISPLAY"), *x = getenv("DISPLAY");
    return (w && *w) || (x && *x);
}

static void display_from_systemd(void)
{
    static const char *const keys[] = { "WAYLAND_DISPLAY=", "DISPLAY=" };
    char *out = NULL, *line, *save = NULL;
    size_t i;

    if (atlas_runl(&out, 3000, "systemctl", "--user", "show-environment", NULL) == 0 && out)
        for (line = strtok_r(out, "\n", &save); line; line = strtok_r(NULL, "\n", &save))
            for (i = 0; i < G_N_ELEMENTS(keys); i++)
                if (!strncmp(line, keys[i], strlen(keys[i])) && line[strlen(keys[i])]) {
                    char name[32];
                    snprintf(name, sizeof(name), "%.*s", (int)strlen(keys[i]) - 1, keys[i]);
                    setenv(name, line + strlen(keys[i]), 1);
                }
    free(out);
}

AtlasDisplay atlas_display_ensure(void)
{
    const char *run = getenv("XDG_RUNTIME_DIR");
    char path[PATH_MAX], name[32];
    int i;

    if (display_known())
        return ATLAS_DISPLAY_KNOWN;
    display_from_systemd();
    if (display_known())
        return ATLAS_DISPLAY_KNOWN;
    for (i = 0; run && *run && i < 10; i++) {
        snprintf(name, sizeof(name), "wayland-%d", i);
        snprintf(path, sizeof(path), "%s/%s", run, name);
        if (socket_answers(path)) {
            setenv("WAYLAND_DISPLAY", name, 1);
            return ATLAS_DISPLAY_FOUND;
        }
    }
    for (i = 0; i < 10; i++) {
        snprintf(path, sizeof(path), "/tmp/.X11-unix/X%d", i);
        if (socket_answers(path)) {
            snprintf(name, sizeof(name), ":%d", i);
            setenv("DISPLAY", name, 1);
            return ATLAS_DISPLAY_FOUND;
        }
    }
    return ATLAS_DISPLAY_NONE;
}

int atlas_open_terminal(const char *const args[])
{
    static const char *const terms[] = { "kitty", "foot", "alacritty", "konsole", "xterm" };
    const char *term = getenv("TERMINAL");
    char self[PATH_MAX];
    ssize_t l = readlink("/proc/self/exe", self, sizeof(self) - 1);
    char *argv[16];
    int n = 0;
    size_t i;

    if (l <= 0)
        return -1;
    self[l] = '\0';
    if (!term || !*term || !atlas_have_cmd(term))
        term = NULL;
    for (i = 0; !term && i < G_N_ELEMENTS(terms); i++)
        if (atlas_have_cmd(terms[i]))
            term = terms[i];
    if (!term)
        return -1;
    atlas_display_ensure();
    argv[n++] = (char *)term;
    argv[n++] = (char *)"-e";
    argv[n++] = self;
    for (i = 0; args[i] && n < (int)G_N_ELEMENTS(argv) - 1; i++)
        argv[n++] = (char *)args[i];
    argv[n] = NULL;
    return g_spawn_async(NULL, argv, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_STDOUT_TO_DEV_NULL |
                         G_SPAWN_STDERR_TO_DEV_NULL, NULL, NULL, NULL, NULL) ? 0 : -1;
}

/* ============================================================ qué falta */

static int lv2_installed(const char *bundle)
{
    static const char *const dirs[] = { "/usr/lib/lv2", "/usr/local/lib/lv2", "/usr/lib64/lv2",
                                        "/usr/lib/x86_64-linux-gnu/lv2", "/usr/lib/aarch64-linux-gnu/lv2" };
    const char *own = getenv("ATLAS_LV2_DIR"), *home = getenv("HOME");
    char path[PATH_MAX];
    size_t i;

    if (own && *own) {
        snprintf(path, sizeof(path), "%s/%s/manifest.ttl", own, bundle);
        return atlas_file_exists(path);
    }
    snprintf(path, sizeof(path), "%s/.lv2/%s/manifest.ttl", home ? home : "", bundle);
    if (atlas_file_exists(path))
        return 1;
    for (i = 0; i < G_N_ELEMENTS(dirs); i++) {
        snprintf(path, sizeof(path), "%s/%s/manifest.ttl", dirs[i], bundle);
        if (atlas_file_exists(path))
            return 1;
    }
    return 0;
}

int atlas_deps_missing(const AtlasDep *out[], int max)
{
    size_t i;
    int n = 0;

    for (i = 0; i < G_N_ELEMENTS(deps) && n < max; i++)
        if (deps[i].command ? !atlas_have_cmd(deps[i].command) : !lv2_installed(deps[i].lv2))
            out[n++] = &deps[i];
    return n;
}

/* "easyeffects, curl" */
static void names(const AtlasDep *const missing[], int n, const char *sep, char *out, size_t size)
{
    size_t used = 0;
    int i;

    out[0] = '\0';
    for (i = 0; i < n && used < size; i++)
        used += (size_t)snprintf(out + used, size - used, "%s%s", i ? sep : "", missing[i]->package);
}

/* ============================================================== comando */

static int status(const AtlasDep *const missing[], int n)
{
    char list[512];
    int i;

    names(missing, n, " ", list, sizeof(list));
    if (atlas_json_mode) {
        JsonBuilder *b = json_builder_new();
        json_builder_begin_object(b);
        json_builder_set_member_name(b, "missing");
        json_builder_begin_array(b);
        for (i = 0; i < n; i++) {
            json_builder_begin_object(b);
            atlas_json_kv_str(b, "package", missing[i]->package);
            atlas_json_kv_str(b, "why", _(missing[i]->why));
            json_builder_end_object(b);
        }
        json_builder_end_array(b);
        atlas_json_kv_bool(b, "can_install", atlas_have_cmd("pacman") && atlas_have_cmd("sudo"));
        json_builder_end_object(b);
        atlas_json_print(b);
        return 0;
    }
    if (!n) {
        puts(_("No falta ningún programa."));
        return 0;
    }
    puts(_("Faltan programas para que todo funcione:"));
    for (i = 0; i < n; i++)
        printf("  %-16s %s\n", missing[i]->package, _(missing[i]->why));
    if (atlas_have_cmd("pacman"))
        printf(_("Para instalarlos: audio-profile deps install  (o sudo pacman -S --needed %s)\n"), list);
    else
        puts(_("Instálalos con el gestor de paquetes de tu sistema."));
    return 1;
}

/* pacman enseña la lista y pide la contraseña y la confirmación en la terminal */
static int install(const AtlasDep *const missing[], int n)
{
    char *argv[G_N_ELEMENTS(deps) + 5];
    int i, k = 0, wait = 0, ok;

    if (!n) {
        puts(_("No falta ningún programa."));
        return 0;
    }
    if (!atlas_have_cmd("pacman") || !atlas_have_cmd("sudo")) {
        status(missing, n);
        return 1;
    }
    argv[k++] = (char *)"sudo";
    argv[k++] = (char *)"pacman";
    argv[k++] = (char *)"-S";
    argv[k++] = (char *)"--needed";
    for (i = 0; i < n; i++)
        argv[k++] = (char *)missing[i]->package;
    argv[k] = NULL;
    puts(_("Atlas va a instalar lo que falta. Se te pedirá la contraseña."));
    fflush(stdout);
    ok = g_spawn_sync(NULL, argv, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_CHILD_INHERITS_STDIN, NULL, NULL, NULL, NULL,
                      &wait, NULL) && g_spawn_check_wait_status(wait, NULL);
    puts(ok ? _("Listo. Atlas abrirá EasyEffects en un momento.")
            : _("No se instaló. Si pacman no encontró los archivos, actualiza el sistema (sudo pacman -Syu) y repite."));
    return ok ? 0 : 1;
}

int atlas_cmd_deps(int argc, char **argv)
{
    const char *sub = argc > 0 ? argv[0] : "status";
    const AtlasDep *missing[G_N_ELEMENTS(deps)];
    int n = atlas_deps_missing(missing, G_N_ELEMENTS(deps)), rc;

    if (!strcmp(sub, "status"))
        return status(missing, n);
    if (!strcmp(sub, "notify")) {
        char list[512], body[1024];
        if (!n)
            return 0;
        names(missing, n, ", ", list, sizeof(list));
        snprintf(body, sizeof(body), _("Falta instalar: %s. Abre Atlas Audio y pulsa «Instalar»."), list);
        atlas_notify("dialog-warning", _("Atlas no puede hacerlo todo"), body);
        return 0;
    }
    if (!strcmp(sub, "install") && argc > 1 && !strcmp(argv[1], "--terminal")) {
        static const char *const args[] = { "deps", "install", "--wait", NULL };
        if (atlas_open_terminal(args) == 0)
            return 0;
        fprintf(stderr, _("No pude abrir una terminal. Ejecuta: audio-profile deps install\n"));
        return 1;
    }
    if (!strcmp(sub, "install")) {
        rc = install(missing, n);
        if (argc > 1 && !strcmp(argv[1], "--wait")) {
            printf(_("\nPulsa Intro para cerrar."));
            fflush(stdout);
            getchar();
        }
        return rc;
    }
    fprintf(stderr, _("Uso: audio-profile deps [status|install]\n"));
    return 2;
}

void atlas_deps_watch(const char *self_exe)
{
    char *argv[] = { (char *)self_exe, (char *)"deps", (char *)"notify", NULL };

    if (self_exe && *self_exe)
        g_spawn_async(NULL, argv, NULL, G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL, NULL, NULL, NULL, NULL);
}
