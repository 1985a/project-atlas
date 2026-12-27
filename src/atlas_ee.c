/* EasyEffects desde Atlas: arranque, vigilancia, salida y aplicaciones excluidas. */
#include <ctype.h>
#include <dirent.h>
#include <limits.h>
#include <signal.h>
#include <sys/stat.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <glib.h>
#include <json-glib/json-glib.h>

#include "atlas.h"
#include "atlas_i18n.h"
#include "atlas_ee.h"
#include "atlas_eq.h"
#include "atlas_deps.h"
#include "atlas_smartvol.h"

#define EE_STOP_WAIT_MS 3000
#define EE_START_WAIT_MS 8000
#define EE_CHECK_RETRY_MS 3000
#define UPMIX_WAIT_MS 4000

/* ======================================================== INI (puro) */

/* Busca la línea «key=» dentro de [group]. Devuelve el inicio de la línea o NULL;
 * en *group_end deja dónde acaba el grupo (para insertar), o NULL si no existe. */
static const char *ini_find(const char *text, const char *group, const char *key, const char **group_end)
{
    char head[160];
    const char *p = text, *g = NULL;
    size_t kl = strlen(key);

    *group_end = NULL;
    snprintf(head, sizeof(head), "[%s]", group);
    while (p && *p) {
        const char *eol = strchr(p, '\n');
        size_t len = eol ? (size_t)(eol - p) : strlen(p);
        if (*p == '[') {
            if (g) {               /* empieza otro grupo: el nuestro acabó */
                *group_end = p;
                return NULL;
            }
            if (len == strlen(head) && !strncmp(p, head, len))
                g = p;
        } else if (g && len > kl && !strncmp(p, key, kl) && p[kl] == '=') {
            return p;
        }
        p = eol ? eol + 1 : NULL;
    }
    if (g)
        *group_end = text + strlen(text);
    return NULL;
}

int atlas_ini_get(const char *text, const char *group, const char *key, char *out, size_t n)
{
    const char *end, *line;
    size_t len;

    if (n)
        out[0] = '\0';
    if (!text || !(line = ini_find(text, group, key, &end)))
        return -1;
    line += strlen(key) + 1;
    len = strcspn(line, "\n");
    snprintf(out, n, "%.*s", (int)len, line);
    return 0;
}

char *atlas_ini_set(const char *text, const char *group, const char *key, const char *value)
{
    const char *end = NULL, *line;
    GString *s = g_string_new(NULL);

    if (!text)
        text = "";
    line = ini_find(text, group, key, &end);
    if (line) {                                    /* sustituir la línea */
        const char *eol = strchr(line, '\n');
        g_string_append_len(s, text, line - text);
        g_string_append_printf(s, "%s=%s\n", key, value);
        if (eol)
            g_string_append(s, eol + 1);
    } else if (end) {                              /* grupo sin la clave: al final del grupo */
        const char *ins = end;
        /* antes de las líneas vacías que separan del grupo siguiente */
        while (ins > text && ins[-1] == '\n' && ins - 1 > text && ins[-2] == '\n')
            ins--;
        g_string_append_len(s, text, ins - text);
        if (s->len && s->str[s->len - 1] != '\n')
            g_string_append_c(s, '\n');
        g_string_append_printf(s, "%s=%s\n", key, value);
        g_string_append(s, ins);
    } else {                                       /* grupo nuevo al final */
        g_string_append(s, text);
        if (s->len && s->str[s->len - 1] != '\n')
            g_string_append_c(s, '\n');
        if (s->len)
            g_string_append_c(s, '\n');
        g_string_append_printf(s, "[%s]\n%s=%s\n", group, key, value);
    }
    return g_string_free(s, FALSE);
}

/* ======================================================= listas (puro) */

int atlas_list_has(const char *list, const char *item)
{
    size_t il = strlen(item);
    const char *p = list;

    if (!list || !il)
        return 0;
    while (*p) {
        size_t len = strcspn(p, ",");
        if (len == il && !strncmp(p, item, il))
            return 1;
        p += len;
        if (*p == ',')
            p++;
    }
    return 0;
}

int atlas_list_add(char *list, size_t n, const char *item)
{
    size_t len = strlen(list);

    if (!*item || strchr(item, ',') || atlas_list_has(list, item) || len + strlen(item) + 2 > n)
        return 0;
    snprintf(list + len, n - len, "%s%s", len ? "," : "", item);
    return 1;
}

int atlas_list_remove(char *list, size_t n, const char *item)
{
    char *out = g_malloc0(n), *copy = g_strdup(list), *tok, *save = NULL;
    int changed = 0;

    for (tok = strtok_r(copy, ",", &save); tok; tok = strtok_r(NULL, ",", &save)) {
        if (!strcmp(tok, item)) {
            changed = 1;
            continue;
        }
        if (*tok)
            atlas_list_add(out, n, tok);
    }
    if (changed)
        snprintf(list, n, "%s", out);
    g_free(out);
    g_free(copy);
    return changed;
}

/* ================================================= proceso y servicio */

static int ee_pids(int *pids, int max)
{
    DIR *d = opendir("/proc");
    struct dirent *e;
    int n = 0;

    if (!d)
        return 0;
    while ((e = readdir(d)) && n < max) {
        char path[300], comm[64] = "";
        FILE *f;
        if (!isdigit((unsigned char)e->d_name[0]))
            continue;
        snprintf(path, sizeof(path), "/proc/%s/comm", e->d_name);
        if (!(f = fopen(path, "r")))
            continue;
        if (fgets(comm, sizeof(comm), f) && !strcmp(comm, "easyeffects\n"))
            pids[n++] = atoi(e->d_name);
        fclose(f);
    }
    closedir(d);
    return n;
}

static int unit_installed(const char *unit)
{
    char path[PATH_MAX], *out = NULL;
    const char *cfg = getenv("XDG_CONFIG_HOME"), *home = getenv("HOME");
    int ok;

    if (cfg && *cfg)
        snprintf(path, sizeof(path), "%s/systemd/user/%s", cfg, unit);
    else
        snprintf(path, sizeof(path), "%s/.config/systemd/user/%s", home ? home : "", unit);
    if (atlas_file_exists(path))
        return 1;
    /* instalado en otro sitio (paquete): que lo diga systemd */
    ok = atlas_runl(&out, 3000, "systemctl", "--user", "cat", unit, NULL) == 0;
    free(out);
    return ok;
}

static int ee_running(void)
{
    int pids[8];
    return ee_pids(pids, 8) > 0;
}

static void ee_stop(void)
{
    int pids[8], n, i;
    long long deadline;

    atlas_runl(NULL, 5000, "systemctl", "--user", "stop", ATLAS_EE_UNIT, NULL);
    n = ee_pids(pids, 8);
    for (i = 0; i < n; i++)
        kill(pids[i], SIGTERM);
    deadline = atlas_now_ms() + EE_STOP_WAIT_MS;
    while (ee_running() && atlas_now_ms() < deadline)
        atlas_msleep(100);
    /* bloqueado no atiende a TERM */
    n = ee_pids(pids, 8);
    for (i = 0; i < n; i++)
        kill(pids[i], SIGKILL);
    for (i = 0; i < 20 && ee_running(); i++)
        atlas_msleep(100);
}

static int ee_start(void)
{
    long long deadline;
    int rc;

    if (!atlas_have_cmd("easyeffects"))
        return -1;
    /* EasyEffects necesita la pantalla también sin ventana */
    if (atlas_display_ensure() == ATLAS_DISPLAY_FOUND)
        atlas_runl(NULL, 3000, "systemctl", "--user", "import-environment",
                   getenv("WAYLAND_DISPLAY") ? "WAYLAND_DISPLAY" : "DISPLAY", NULL);
    if (unit_installed(ATLAS_EE_UNIT))
        rc = atlas_runl(NULL, 10000, "systemctl", "--user", "start", ATLAS_EE_UNIT, NULL);
    else
        /* sin el servicio: en su propia unidad para no morir con el daemon */
        rc = atlas_runl(NULL, 10000, "systemd-run", "--user", "--collect", "--quiet",
                        "--setenv=QSG_RENDER_LOOP=basic", "--setenv=QT_LOGGING_RULES=default.warning=false",
                        "easyeffects", "--service-mode", "-w", NULL);
    if (rc != 0)
        return -1;
    deadline = atlas_now_ms() + EE_START_WAIT_MS;
    while (atlas_now_ms() < deadline) {
        if (atlas_eq_easyeffects_state() == ATLAS_EE_RUNNING)
            return 0;
        atlas_msleep(250);
    }
    return -1;
}

int atlas_ee_restart(void)
{
    ee_stop();
    return ee_start();
}

/* ===================================================== configuración */

static void ee_config_path(char *buf, size_t n)
{
    const char *x = getenv("ATLAS_EE_CONFIG"), *cfg = getenv("XDG_CONFIG_HOME"), *home = getenv("HOME");

    if (x && *x)
        snprintf(buf, n, "%s", x);
    else if (cfg && *cfg)
        snprintf(buf, n, "%s/easyeffects/db/easyeffectsrc", cfg);
    else
        snprintf(buf, n, "%s/.config/easyeffects/db/easyeffectsrc", home ? home : "");
}

static int ee_config_get(const char *group, const char *key, char *out, size_t n)
{
    char path[PATH_MAX], *text;
    int rc;

    ee_config_path(path, sizeof(path));
    text = atlas_read_file(path, 1 << 20);
    rc = atlas_ini_get(text, group, key, out, n);
    free(text);
    return rc;
}

int atlas_ee_config_get(const char *group, const char *key, char *out, size_t n)
{
    return ee_config_get(group, key, out, n);
}

/* Cambia varias claves de [StreamOutputs] con EasyEffects parado; lo vuelve a
 * arrancar si estaba abierto. keys/values terminan en NULL. */
static int ee_config_set_outputs(const char *const keys[], const char *const values[])
{
    char path[PATH_MAX], cur[1024], *text, *next;
    int i, changed = 0, was = 0, rc = 0;

    ee_config_path(path, sizeof(path));
    for (i = 0; keys[i]; i++)
        if (ee_config_get("StreamOutputs", keys[i], cur, sizeof(cur)) != 0 || strcmp(cur, values[i]))
            changed = 1;
    if (!changed)
        return 0;
    if (!getenv("ATLAS_EE_CONFIG") && (was = ee_running()))
        ee_stop();
    text = atlas_read_file(path, 1 << 20);
    for (i = 0; keys[i]; i++) {
        next = atlas_ini_set(text, "StreamOutputs", keys[i], values[i]);
        free(text);
        text = next;
    }
    {
        char dir[PATH_MAX];
        snprintf(dir, sizeof(dir), "%s", path);
        if (strrchr(dir, '/'))
            *strrchr(dir, '/') = '\0';
        atlas_mkdirs(dir);
    }
    if (atlas_write_file_atomic(path, text) != 0)
        rc = -1;
    g_free(text);
    if (was && ee_start() != 0)
        rc = -1;
    return rc;
}

/* ======================================================== ee (comando) */

static const char *state_name(int st)
{
    return st == ATLAS_EE_RUNNING ? _("abierto y responde")
           : st == ATLAS_EE_STUCK ? _("abierto pero NO responde (bloqueado)")
           : st == ATLAS_EE_CLOSED ? _("cerrado") : _("no instalado");
}

static int launcher(int on)
{
    char src[PATH_MAX] = "", dst[PATH_MAX], *text;
    const char *home = getenv("HOME");
    const char *cands[] = { "/usr/share/applications/com.github.wwmm.easyeffects.desktop", NULL };
    GString *out;
    char **lines;
    int i;

    snprintf(dst, sizeof(dst), "%s/.local/share/applications/com.github.wwmm.easyeffects.desktop", home ? home : "");
    if (!on) {
        if (atlas_file_exists(dst)) {
            text = atlas_read_file(dst, 1 << 16);
            if (text && strstr(text, "X-Atlas=1"))
                unlink(dst);
            free(text);
        }
        puts(_("Acceso directo de EasyEffects: el del sistema."));
        return 0;
    }
    for (i = 0; cands[i]; i++)
        if (atlas_file_exists(cands[i]))
            snprintf(src, sizeof(src), "%s", cands[i]);
    if (!src[0] || !(text = atlas_read_file(src, 1 << 16))) {
        fprintf(stderr, _("No encontré el acceso directo de EasyEffects del sistema.\n"));
        return 1;
    }
    out = g_string_new(NULL);
    lines = g_strsplit(text, "\n", -1);
    for (i = 0; lines[i]; i++) {
        if (!strncmp(lines[i], "Exec=", 5))
            g_string_append_printf(out, "Exec=env QSG_RENDER_LOOP=basic QT_LOGGING_RULES=default.warning=false %s\n",
                                   lines[i] + 5);
        else if (lines[i][0] || lines[i + 1])
            g_string_append_printf(out, "%s\n", lines[i]);
        if (!strcmp(lines[i], "[Desktop Entry]"))
            g_string_append(out, "X-Atlas=1\n");
    }
    g_strfreev(lines);
    free(text);
    {
        char dir[PATH_MAX];
        snprintf(dir, sizeof(dir), "%s/.local/share/applications", home ? home : "");
        atlas_mkdirs(dir);
    }
    i = atlas_write_file_atomic(dst, out->str);
    g_string_free(out, TRUE);
    if (i != 0)
        return 1;
    puts(_("Acceso directo de EasyEffects: abre sin el bloqueo de Qt Quick y sin avisos en el registro."));
    return 0;
}

AtlasEeAction atlas_ee_action(int state, int starting, int needed)
{
    if (state == ATLAS_EE_STUCK)
        return ATLAS_EE_REOPEN;
    return state == ATLAS_EE_CLOSED && !starting && needed ? ATLAS_EE_OPEN : ATLAS_EE_LEAVE;
}

/* ¿Lo usa algo de lo que Atlas tiene encendido? */
static int ee_needed(void)
{
    return atlas_conf_bool("eq.enabled") ||
           (atlas_conf_bool("smartvol.enabled") && atlas_sv_engine(NULL) == ATLAS_SV_ENGINE_SW);
}

static int open_closed(void)
{
    if (ee_start() != 0) {
        printf(_("EasyEffects estaba cerrado y no pude abrirlo.\n"));
        return 1;
    }
    printf(_("EasyEffects estaba cerrado: abierto y responde.\n"));
    atlas_notify("audio-card", _("EasyEffects estaba cerrado"),
                 _("Atlas lo abrió: hace falta para el ecualizador y Smart Volume. Se cambia en Opciones."));
    return 0;
}

static int check(int repair, int quiet)
{
    int st = atlas_eq_easyeffects_state();
    AtlasEeAction action;

    if (st == ATLAS_EE_STUCK) {
        /* un momento ocupado no es un bloqueo: segunda oportunidad */
        atlas_msleep(EE_CHECK_RETRY_MS);
        st = atlas_eq_easyeffects_state();
    }
    action = atlas_ee_action(st, st == ATLAS_EE_CLOSED && ee_running(), atlas_conf_bool("ee.keep_open") && ee_needed());
    if (repair && action == ATLAS_EE_OPEN)
        return open_closed();
    if (action != ATLAS_EE_REOPEN || !repair) {
        if (!quiet || st == ATLAS_EE_STUCK)
            printf(_("EasyEffects: %s\n"), state_name(st));
        return st == ATLAS_EE_STUCK;
    }
    if (atlas_ee_restart() == 0) {
        printf(_("EasyEffects estaba bloqueado: reiniciado y responde.\n"));
        return 0;
    }
    printf(_("EasyEffects estaba bloqueado y no pude reiniciarlo.\n"));
    return 1;
}

int atlas_cmd_ee(int argc, char **argv)
{
    const char *sub = argc > 0 ? argv[0] : "status";

    if (!strcmp(sub, "status")) {
        char dev[256] = "", bl[1024] = "";
        int st = atlas_eq_easyeffects_state();
        ee_config_get("StreamOutputs", "outputDevice", dev, sizeof(dev));
        ee_config_get("StreamOutputs", "blocklist", bl, sizeof(bl));
        if (atlas_json_mode) {
            JsonBuilder *b = json_builder_new();
            json_builder_begin_object(b);
            atlas_json_kv_str(b, "state", st == ATLAS_EE_RUNNING ? "running" : st == ATLAS_EE_STUCK ? "stuck"
                                          : st == ATLAS_EE_CLOSED ? "closed" : "missing");
            atlas_json_kv_bool(b, "service", unit_installed(ATLAS_EE_UNIT));
            atlas_json_kv_bool(b, "autostart", atlas_runl(NULL, 3000, "systemctl", "--user", "is-enabled", "--quiet",
                                                          ATLAS_EE_UNIT, NULL) == 0);
            atlas_json_kv_bool(b, "watchdog", atlas_conf_int("ee.watchdog_seconds") > 0);
            atlas_json_kv_bool(b, "keep_open", atlas_conf_bool("ee.keep_open"));
            atlas_json_kv_str(b, "output_device", dev);
            atlas_json_kv_str(b, "blocklist", bl);
            json_builder_end_object(b);
            atlas_json_print(b);
            return 0;
        }
        printf(_("EasyEffects      : %s\n"), state_name(st));
        printf(_("Servicio         : %s\n"), unit_installed(ATLAS_EE_UNIT) ? ATLAS_EE_UNIT : _("no instalado"));
        printf(_("Al iniciar sesión: %s\n"), atlas_runl(NULL, 3000, "systemctl", "--user", "is-enabled", "--quiet",
                                                     ATLAS_EE_UNIT, NULL) == 0 ? _("sí") : _("no"));
        printf(_("Vigilancia       : %s\n"), atlas_conf_int("ee.watchdog_seconds") > 0 ? "cada pocos minutos" : "apagada");
        printf(_("Salida           : %s\n"), dev[0] ? dev : _("(la por defecto)"));
        printf(_("Excluidas        : %s\n"), bl[0] ? bl : _("(ninguna)"));
        return 0;
    }
    if (!strcmp(sub, "check")) {
        int repair = 0, quiet = 0, i;
        for (i = 1; i < argc; i++) {
            repair |= !strcmp(argv[i], "--repair");
            quiet |= !strcmp(argv[i], "--quiet");
        }
        return check(repair, quiet);
    }
    if (!strcmp(sub, "restart") || !strcmp(sub, "start")) {
        if (atlas_eq_easyeffects_state() == ATLAS_EE_MISSING) {
            fprintf(stderr, _("EasyEffects no está instalado.\n"));
            return 1;
        }
        if ((!strcmp(sub, "start") && atlas_eq_easyeffects_state() == ATLAS_EE_RUNNING) || atlas_ee_restart() == 0) {
            puts(_("EasyEffects abierto y responde."));
            return 0;
        }
        fprintf(stderr, _("EasyEffects no arrancó o no responde.\n"));
        return 1;
    }
    if (!strcmp(sub, "autostart") && argc > 1 && (!strcmp(argv[1], "on") || !strcmp(argv[1], "off"))) {
        int on = !strcmp(argv[1], "on");
        if (!unit_installed(ATLAS_EE_UNIT)) {
            fprintf(stderr, _("Falta %s (make install).\n"), ATLAS_EE_UNIT);
            return 1;
        }
        if (atlas_runl(NULL, 5000, "systemctl", "--user", on ? "enable" : "disable", ATLAS_EE_UNIT, NULL) != 0)
            return 1;
        /* si ya está abierto por otro lado, pasa al servicio (sin el bloqueo) */
        if (on && atlas_ee_restart() != 0)
            fprintf(stderr, _("Aviso: EasyEffects no respondió tras arrancarlo.\n"));
        printf(_("EasyEffects al iniciar sesión: %s\n"), on ? _("sí") : _("no"));
        return 0;
    }
    if (!strcmp(sub, "launcher") && argc > 1 && (!strcmp(argv[1], "on") || !strcmp(argv[1], "off")))
        return launcher(!strcmp(argv[1], "on"));
    if (!strcmp(sub, "keep-open") && argc > 1 && (!strcmp(argv[1], "on") || !strcmp(argv[1], "off"))) {
        atlas_conf_set("ee.keep_open", !strcmp(argv[1], "on") ? "yes" : "no");
        printf(_("Abrir EasyEffects si está cerrado: %s\n"), !strcmp(argv[1], "on") ? _("sí") : _("no"));
        return 0;
    }
    if (!strcmp(sub, "watchdog") && argc > 1 && (!strcmp(argv[1], "on") || !strcmp(argv[1], "off"))) {
        atlas_conf_set("ee.watchdog_seconds", !strcmp(argv[1], "on") ? "120" : "0");
        printf(_("Vigilancia de EasyEffects: %s\n"), !strcmp(argv[1], "on") ? _("activa") : "apagada");
        return 0;
    }
    fprintf(stderr, _("Uso: audio-profile ee [status|check [--repair]|restart|autostart on|off|"
                    "launcher on|off|watchdog on|off|keep-open on|off]\n"));
    return 2;
}

void atlas_ee_watchdog(const char *self_exe)
{
    char *argv[] = { (char *)self_exe, "ee", "check", "--repair", "--quiet", NULL };

    if (!self_exe || !*self_exe || atlas_conf_int("ee.watchdog_seconds") <= 0 ||
        (!atlas_conf_bool("ee.keep_open") && !ee_running()))
        return;
    /* la consulta puede tardar unos segundos: otro proceso, el daemon no espera */
    g_spawn_async(NULL, argv, NULL, G_SPAWN_STDERR_TO_DEV_NULL, NULL, NULL, NULL, NULL);
}

/* ¿Algún elemento de la lista separada por comas es principio de value?
 * (EasyEffects compara así su lista de excluidos.) */
static int prefix_listed(const char *list, const char *value)
{
    char *copy = g_strdup(list), *tok, *save = NULL;
    int hit = 0;

    for (tok = strtok_r(copy, ",", &save); tok && !hit; tok = strtok_r(NULL, ",", &save)) {
        tok = g_strstrip(tok);
        hit = *tok && !strncmp(value, tok, strlen(tok));
    }
    g_free(copy);
    return hit;
}

/* Recorre los streams de los programas de la lista (por binario).
 * - learn: nombres de stream que EasyEffects no reconocería. Los juegos de
 *   Wine/Proton entran por pipewire-pulse y PipeWire no anuncia su binario,
 *   solo el nombre («American Truck Simulator»), que es lo único que mira
 *   EasyEffects al decidir si lo excluye.
 * - move: los manda a la tarjeta (WirePlumber recuerda su última salida y
 *   seguirían en EasyEffects aunque ya estén excluidos). */
static void scan_listed(const char *apps, const char *bl, char *learn, size_t ln, int move)
{
    char dev[256] = "", *json = NULL;
    JsonParser *p;
    guint i;

    if (learn && ln)
        learn[0] = '\0';
    ee_config_get("StreamOutputs", "outputDevice", dev, sizeof(dev));
    if ((move && (!dev[0] || !strcmp(dev, ATLAS_UPMIX_SINK))) ||
        atlas_runl(&json, 4000, "pactl", "-f", "json", "list", "sink-inputs", NULL) != 0 || !json) {
        free(json);
        return;
    }
    p = json_parser_new();
    if (json_parser_load_from_data(p, json, -1, NULL) && JSON_NODE_HOLDS_ARRAY(json_parser_get_root(p))) {
        JsonArray *a = json_node_get_array(json_parser_get_root(p));
        for (i = 0; i < json_array_get_length(a); i++) {
            JsonObject *o = json_array_get_object_element(a, i), *pr;
            const char *bin, *name;
            char idx[24];
            if (!json_object_has_member(o, "properties"))
                continue;
            pr = json_object_get_object_member(o, "properties");
            bin = json_object_has_member(pr, "application.process.binary")
                      ? json_object_get_string_member(pr, "application.process.binary") : NULL;
            name = json_object_has_member(pr, "node.name") ? json_object_get_string_member(pr, "node.name") : NULL;
            if (!bin || !prefix_listed(apps, bin))
                continue;
            if (learn && name && *name && !strchr(name, ',') && strlen(name) < 128 &&
                !prefix_listed(bl, name))
                atlas_list_add(learn, ln, name);
            if (move) {
                snprintf(idx, sizeof(idx), "%" G_GINT64_FORMAT, json_object_get_int_member(o, "index"));
                atlas_runl(NULL, 3000, "pactl", "move-sink-input", idx, dev, NULL);
            }
        }
    }
    g_object_unref(p);
    free(json);
}

/* 5.1 directo en marcha: encendido y con altavoces. */
static int surround_active(void)
{
    return atlas_conf_bool("surround.enabled") && atlas_output_mode() == ATLAS_OUT_SPEAKERS;
}

/* Pone o quita los programas de la lista de los excluidos de EasyEffects. */
static int surround_exclude(const char *apps, int on)
{
    char bl[2048] = "", *copy = g_strdup(apps), *tok, *save = NULL;
    const char *k[] = { "blocklist", NULL }, *v[] = { bl, NULL };
    int changed = 0;

    ee_config_get("StreamOutputs", "blocklist", bl, sizeof(bl));
    for (tok = strtok_r(copy, ",", &save); tok; tok = strtok_r(NULL, ",", &save))
        changed |= on ? atlas_list_add(bl, sizeof(bl), tok) : atlas_list_remove(bl, sizeof(bl), tok);
    g_free(copy);
    return changed ? ee_config_set_outputs(k, v) : 0;
}

/* Con el 5.1 directo encendido: aprende los nombres de stream que hagan falta
 * (reinicia EasyEffects solo si hay alguno nuevo) y manda los programas de la
 * lista a la tarjeta. Devuelve cuántos nombres aprendió, o -1 si falló. */
static int surround_sync(void)
{
    char apps[1024], bl[2048] = "", learn[512], *tok, *save = NULL;
    int n = 0;

    snprintf(apps, sizeof(apps), "%s", atlas_conf_get("surround.apps"));
    ee_config_get("StreamOutputs", "blocklist", bl, sizeof(bl));
    scan_listed(apps, bl, learn, sizeof(learn), 0);
    for (tok = strtok_r(learn, ",", &save); tok; tok = strtok_r(NULL, ",", &save)) {
        tok = g_strstrip(tok);
        if (*tok && atlas_list_add(bl, sizeof(bl), tok)) {
            atlas_list_add(apps, sizeof(apps), tok);   /* «off» lo quita igual que los demás */
            n++;
        }
    }
    if (n) {
        const char *k[] = { "blocklist", NULL }, *v[] = { bl, NULL };
        atlas_conf_set("surround.apps", apps);
        if (ee_config_set_outputs(k, v) != 0)
            return -1;
    }
    scan_listed(apps, bl, NULL, 0, 1);
    return n;
}

void atlas_surround_watch(const char *self_exe)
{
    char *argv[] = { (char *)self_exe, "surround", "learn", NULL };

    if (!self_exe || !*self_exe || !surround_active() || !ee_running())
        return;
    g_spawn_async(NULL, argv, NULL, G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL,
                  NULL, NULL, NULL, NULL);
}

void atlas_surround_output_changed(AtlasOutputMode m)
{
    char apps[1024];

    if (!atlas_conf_bool("surround.enabled") || atlas_eq_easyeffects_state() == ATLAS_EE_MISSING)
        return;
    snprintf(apps, sizeof(apps), "%s", atlas_conf_get("surround.apps"));
    if (surround_exclude(apps, m == ATLAS_OUT_SPEAKERS) != 0)
        fprintf(stderr, _("No pude cambiar las aplicaciones excluidas de EasyEffects.\n"));
    if (m == ATLAS_OUT_SPEAKERS)
        surround_sync();
}

/* ===================================================== surround (5.1) */

int atlas_cmd_surround(int argc, char **argv)
{
    const char *sub = argc > 0 ? argv[0] : "status";
    char apps[1024], bl[2048] = "";
    int changed = 0;

    snprintf(apps, sizeof(apps), "%s", atlas_conf_get("surround.apps"));
    ee_config_get("StreamOutputs", "blocklist", bl, sizeof(bl));

    if ((!strcmp(sub, "add") || !strcmp(sub, "remove")) && argc > 1) {
        if (!atlas_safe_name(argv[1])) {
            fprintf(stderr, _("Nombre de programa no válido.\n"));
            return 2;
        }
        if (!strcmp(sub, "add") ? atlas_list_add(apps, sizeof(apps), argv[1])
                                : atlas_list_remove(apps, sizeof(apps), argv[1]))
            atlas_conf_set("surround.apps", apps);
        if (!strcmp(sub, "remove") && atlas_list_remove(bl, sizeof(bl), argv[1]))
            changed = 1;
        if (!strcmp(sub, "add") && surround_active())
            changed |= atlas_list_add(bl, sizeof(bl), argv[1]);
        if (changed) {
            const char *k[] = { "blocklist", NULL }, *v[] = { bl, NULL };
            if (ee_config_set_outputs(k, v) != 0)
                return 1;
        }
        if (!strcmp(sub, "add") && surround_active())
            surround_sync();
        printf(_("Programas con 5.1 directo: %s\n"), apps);
        return 0;
    }
    if (!strcmp(sub, "on") || !strcmp(sub, "off")) {
        int on = !strcmp(sub, "on"), hp = atlas_output_mode() == ATLAS_OUT_HEADPHONES;
        if (surround_exclude(apps, on && !hp) != 0) {
            fprintf(stderr, _("No pude cambiar la configuración de EasyEffects.\n"));
            return 1;
        }
        atlas_conf_set("surround.enabled", on ? "yes" : "no");
        if (surround_active())
            surround_sync();
        printf("%s\n", on && hp ? _("5.1 directo: se aplicará al volver a los altavoces.")
                          : on ? _("5.1 directo: vídeo y juegos van a la tarjeta sin pasar por EasyEffects.")
                          : _("5.1 directo apagado: todo pasa por EasyEffects (en estéreo)."));
        return 0;
    }
    if (!strcmp(sub, "learn")) {   /* lo llama el daemon */
        int n = surround_active() ? surround_sync() : 0;
        if (n > 0)
            printf(_("5.1 directo: %d programa(s) nuevo(s) en la lista.\n"), n);
        return n < 0;
    }
    if (!strcmp(sub, "status")) {
        if (atlas_json_mode) {
            JsonBuilder *b = json_builder_new();
            json_builder_begin_object(b);
            atlas_json_kv_bool(b, "enabled", atlas_conf_bool("surround.enabled"));
            atlas_json_kv_str(b, "apps", apps);
            json_builder_end_object(b);
            atlas_json_print(b);
            return 0;
        }
        printf(_("5.1 directo : %s\nProgramas   : %s\n"), atlas_conf_bool("surround.enabled") ? _("sí") : _("no"), apps);
        return 0;
    }
    fprintf(stderr, _("Uso: audio-profile surround [status|on|off|add <programa>|remove <programa>]\n"));
    return 2;
}

/* ============================================ upmix (5 altavoces) */

static void upmix_saved_path(char *buf, size_t n)
{
    snprintf(buf, n, "%s/upmix-saved-output", atlas_state_dir());
}

/* Modo de la mezcla: "suave" o "fiesta". */
static const char *upmix_mode(void)
{
    return !strcmp(atlas_conf_get("upmix.mode"), "fiesta") ? "fiesta" : "suave";
}

/* El servicio lee %S/audio-profile/upmix.conf: un enlace al filtro del modo. */
static int upmix_link(void)
{
    char src[PATH_MAX], dst[PATH_MAX];

    snprintf(src, sizeof(src), "%s/pipewire/atlas-upmix-%s.conf", atlas_data_dir(), upmix_mode());
    if (!atlas_file_exists(src))   /* árbol de desarrollo: data/pipewire */
        snprintf(src, sizeof(src), "%s/data/pipewire/atlas-upmix-%s.conf", atlas_data_dir(), upmix_mode());
    if (!atlas_file_exists(src)) {
        fprintf(stderr, _("Falta %s (make install).\n"), src);
        return -1;
    }
    atlas_mkdirs(atlas_state_dir());
    snprintf(dst, sizeof(dst), "%s/upmix.conf", atlas_state_dir());
    unlink(dst);
    return symlink(src, dst) == 0 ? 0 : -1;
}

static int sink_exists(const char *name)
{
    char *out = NULL;
    int found = 0;

    if (atlas_runl(&out, 3000, "pactl", "list", "short", "sinks", NULL) == 0 && out) {
        char *line, *save = NULL;
        for (line = strtok_r(out, "\n", &save); line && !found; line = strtok_r(NULL, "\n", &save)) {
            char *f = strchr(line, '\t');
            if (f && !strncmp(f + 1, name, strlen(name)) && f[1 + strlen(name)] == '\t')
                found = 1;
        }
    }
    free(out);
    return found;
}

/* EasyEffects a la mezcla (on) o a la salida que tenía antes (off).
 * stop_unit: además se para el servicio y deja de arrancar con la sesión
 * (al apagarlo tú; al pasar a auriculares sigue listo para volver). */
static int upmix_route(int on, int stop_unit)
{
    char saved[PATH_MAX], dev[256] = "", use[16] = "";

    upmix_saved_path(saved, sizeof(saved));
    if (on) {
        long long deadline;
        if (upmix_link() != 0)
            return -1;
        /* enable: tras reiniciar el PC la mezcla vuelve a estar ahí antes que EasyEffects */
        if (atlas_runl(NULL, 8000, "systemctl", "--user", "enable", "--now", ATLAS_UPMIX_UNIT, NULL) != 0)
            return -1;
        deadline = atlas_now_ms() + UPMIX_WAIT_MS;
        while (!sink_exists(ATLAS_UPMIX_SINK) && atlas_now_ms() < deadline)
            atlas_msleep(200);
        if (!sink_exists(ATLAS_UPMIX_SINK))
            return -1;
        ee_config_get("StreamOutputs", "outputDevice", dev, sizeof(dev));
        ee_config_get("StreamOutputs", "useDefaultOutputDevice", use, sizeof(use));
        if (strcmp(dev, ATLAS_UPMIX_SINK)) {
            char *line = g_strdup_printf("%s\n%s\n", dev, use[0] ? use : "true");
            atlas_write_file_atomic(saved, line);
            g_free(line);
        }
        {
            const char *k[] = { "outputDevice", "useDefaultOutputDevice", NULL };
            const char *v[] = { ATLAS_UPMIX_SINK, "false", NULL };
            return ee_config_set_outputs(k, v);
        }
    }
    {
        char *text = atlas_read_file(saved, 4096), *nl;
        const char *k[] = { "outputDevice", "useDefaultOutputDevice", NULL };
        const char *v[3] = { "", "true", NULL };
        int rc;
        if (text && (nl = strchr(text, '\n'))) {
            *nl = '\0';
            snprintf(dev, sizeof(dev), "%s", text);
            snprintf(use, sizeof(use), "%.*s", (int)strcspn(nl + 1, "\n"), nl + 1);
            v[0] = dev;
            v[1] = use[0] ? use : "true";
        }
        free(text);
        ee_config_get("StreamOutputs", "outputDevice", saved, sizeof(saved));
        rc = strcmp(saved, ATLAS_UPMIX_SINK) ? 0 : ee_config_set_outputs(k, v);
        if (stop_unit)
            atlas_runl(NULL, 8000, "systemctl", "--user", "disable", "--now", ATLAS_UPMIX_UNIT, NULL);
        return rc;
    }
}

void atlas_upmix_output_changed(AtlasOutputMode m)
{
    if (!atlas_conf_bool("upmix.enabled"))
        return;
    /* con auriculares no hay 5 altavoces: EasyEffects vuelve a su salida */
    upmix_route(m == ATLAS_OUT_SPEAKERS, 0);
}

int atlas_cmd_upmix(int argc, char **argv)
{
    const char *sub = argc > 0 ? argv[0] : "status";

    if (!strcmp(sub, "on") || !strcmp(sub, "off")) {
        int on = !strcmp(sub, "on");
        if (on && !unit_installed(ATLAS_UPMIX_UNIT)) {
            fprintf(stderr, _("Falta %s (make install).\n"), ATLAS_UPMIX_UNIT);
            return 1;
        }
        atlas_conf_set("upmix.enabled", on ? "yes" : "no");
        if (on && atlas_output_mode() == ATLAS_OUT_HEADPHONES) {
            puts(_("Música en todos los altavoces: activada (se aplicará al volver a los altavoces)."));
            return 0;
        }
        if (upmix_route(on, !on) != 0) {
            fputs(on ? _("No pude activar la mezcla a 5 altavoces.\n") : _("No pude quitar la mezcla a 5 altavoces.\n"), stderr);
            if (on) {
                atlas_conf_set("upmix.enabled", "no");
                upmix_route(0, 1);
            }
            return 1;
        }
        printf(_("Música en todos los altavoces: %s\n"), on ? _("sí") : _("no"));
        return 0;
    }
    if (!strcmp(sub, "mode") && argc > 1) {
        if (strcmp(argv[1], "suave") && strcmp(argv[1], "fiesta")) {
            fprintf(stderr, _("Modos: suave (ambiente discreto) o fiesta (llenar la sala).\n"));
            return 2;
        }
        atlas_conf_set("upmix.mode", argv[1]);
        if (upmix_link() != 0)
            return 1;
        /* el sink se llama igual: EasyEffects vuelve a él solo, sin reiniciarlo */
        if (atlas_runl(NULL, 3000, "systemctl", "--user", "is-active", "--quiet", ATLAS_UPMIX_UNIT, NULL) == 0)
            atlas_runl(NULL, 8000, "systemctl", "--user", "restart", ATLAS_UPMIX_UNIT, NULL);
        printf(_("Música en todos los altavoces, modo %s.\n"), argv[1]);
        return 0;
    }
    if (!strcmp(sub, "status")) {
        int on = atlas_conf_bool("upmix.enabled"), live = sink_exists(ATLAS_UPMIX_SINK);
        if (atlas_json_mode) {
            JsonBuilder *b = json_builder_new();
            json_builder_begin_object(b);
            atlas_json_kv_bool(b, "enabled", on);
            atlas_json_kv_bool(b, "active", live);
            atlas_json_kv_str(b, "mode", upmix_mode());
            json_builder_end_object(b);
            atlas_json_print(b);
            return 0;
        }
        printf(_("Música en todos los altavoces: %s%s (modo %s)\n"), on ? _("sí") : _("no"),
               on && !live ? _(" (ahora no: auriculares o servicio parado)") : "", upmix_mode());
        return 0;
    }
    fprintf(stderr, _("Uso: audio-profile upmix [status|on|off|mode suave|fiesta]\n"));
    return 2;
}

/* ================================================ móvil y bandeja */

static int unit_enabled(const char *unit)
{
    return atlas_runl(NULL, 3000, "systemctl", "--user", "is-enabled", "--quiet", unit, NULL) == 0;
}

static int unit_active(const char *unit)
{
    return atlas_runl(NULL, 3000, "systemctl", "--user", "is-active", "--quiet", unit, NULL) == 0;
}

static int unit_switch(const char *unit, int on)
{
    if (!unit_installed(unit)) {
        fprintf(stderr, _("Falta %s (make install).\n"), unit);
        return -1;
    }
    return atlas_runl(NULL, 10000, "systemctl", "--user", on ? "enable" : "disable", "--now", unit, NULL) == 0 ? 0
                                                                                                           : -1;
}

static void remote_key_path(char *buf, size_t n)
{
    snprintf(buf, n, "%s/remote.key", atlas_config_dir());
}

/* Clave de 128 bits; solo la lee tu usuario. */
static int remote_key(char *out, size_t n, int create)
{
    char path[PATH_MAX], *k;
    unsigned char raw[16];
    FILE *f;
    int i;

    remote_key_path(path, sizeof(path));
    if ((k = atlas_read_file(path, 256))) {
        snprintf(out, n, "%.*s", (int)strcspn(k, "\n"), k);
        free(k);
        if (strlen(out) == 32)
            return 0;
    }
    if (!create || !(f = fopen("/dev/urandom", "rb")))
        return -1;
    i = fread(raw, 1, sizeof(raw), f) == sizeof(raw);
    fclose(f);
    if (!i || n < 33)
        return -1;
    for (i = 0; i < 16; i++)
        snprintf(out + i * 2, 3, "%02x", raw[i]);
    atlas_mkdirs(atlas_config_dir());
    {
        mode_t old = umask(077);
        i = atlas_write_file_atomic(path, out);
        umask(old);
    }
    chmod(path, 0600);
    return i;
}

/* IPv4 de la red local (la primera global). */
static void lan_ip(char *out, size_t n)
{
    char *txt = NULL, *p;

    snprintf(out, n, _("IP-DE-ESTE-PC"));
    if (atlas_runl(&txt, 3000, "ip", "-4", "-o", "addr", "show", "scope", "global", NULL) == 0 && txt &&
        (p = strstr(txt, " inet "))) {
        p += 6;
        snprintf(out, n, "%.*s", (int)strcspn(p, "/ "), p);
    }
    free(txt);
}

int atlas_cmd_remote(int argc, char **argv)
{
    const char *sub = argc > 0 ? argv[0] : "status";
    char key[64] = "", ip[64], url[256];

    if (!strcmp(sub, "on") || !strcmp(sub, "off")) {
        int on = !strcmp(sub, "on");
        if (on && remote_key(key, sizeof(key), 1) != 0) {
            fprintf(stderr, _("No pude crear la clave de acceso.\n"));
            return 1;
        }
        if (unit_switch(ATLAS_REMOTE_UNIT, on) != 0)
            return 1;
        if (!on) {
            puts(_("Control desde el móvil: apagado."));
            return 0;
        }
    } else if (!strcmp(sub, "new-key")) {
        char path[PATH_MAX];
        remote_key_path(path, sizeof(path));
        unlink(path);
        if (remote_key(key, sizeof(key), 1) != 0)
            return 1;
        if (unit_active(ATLAS_REMOTE_UNIT))
            atlas_runl(NULL, 10000, "systemctl", "--user", "restart", ATLAS_REMOTE_UNIT, NULL);
        puts(_("Clave nueva: el enlace anterior deja de funcionar."));
    } else if (strcmp(sub, "status")) {
        fprintf(stderr, _("Uso: audio-profile remote [status|on|off|new-key]\n"));
        return 2;
    }
    remote_key(key, sizeof(key), 0);
    lan_ip(ip, sizeof(ip));
    snprintf(url, sizeof(url), "http://%s:%d/#%s", ip, atlas_conf_int("remote.port"), key);
    if (atlas_json_mode) {
        JsonBuilder *b = json_builder_new();
        json_builder_begin_object(b);
        atlas_json_kv_bool(b, "enabled", unit_enabled(ATLAS_REMOTE_UNIT));
        atlas_json_kv_bool(b, "active", unit_active(ATLAS_REMOTE_UNIT));
        atlas_json_kv_str(b, "url", key[0] ? url : "");
        json_builder_end_object(b);
        atlas_json_print(b);
        return 0;
    }
    if (!unit_active(ATLAS_REMOTE_UNIT)) {
        puts(_("Control desde el móvil: apagado (audio-profile remote on)."));
        return 0;
    }
    printf(_("Control desde el móvil: activo. Abre en el móvil (misma red):\n  %s\n"), url);
    return 0;
}

int atlas_cmd_tray(int argc, char **argv)
{
    const char *sub = argc > 0 ? argv[0] : "status";

    if (!strcmp(sub, "on") || !strcmp(sub, "off")) {
        if (unit_switch(ATLAS_TRAY_UNIT, !strcmp(sub, "on")) != 0)
            return 1;
        printf(_("Icono en la bandeja: %s\n"), !strcmp(sub, "on") ? _("sí") : _("no"));
        return 0;
    }
    if (!strcmp(sub, "status")) {
        if (atlas_json_mode) {
            JsonBuilder *b = json_builder_new();
            json_builder_begin_object(b);
            atlas_json_kv_bool(b, "enabled", unit_enabled(ATLAS_TRAY_UNIT));
            atlas_json_kv_bool(b, "active", unit_active(ATLAS_TRAY_UNIT));
            json_builder_end_object(b);
            atlas_json_print(b);
            return 0;
        }
        printf(_("Icono en la bandeja: %s\n"), unit_active(ATLAS_TRAY_UNIT) ? _("sí") : _("no"));
        return 0;
    }
    fprintf(stderr, _("Uso: audio-profile tray [status|on|off]\n"));
    return 2;
}
