#define _GNU_SOURCE
#include <ctype.h>
#include <dirent.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <json-glib/json-glib.h>

#include "atlas.h"
#include "atlas_i18n.h"
#include "atlas_rt.h"

/* ================================================================ puras */

int atlas_rt_stat_is_rt(const char *stat, int *prio)
{
    const char *p;
    char *end;
    long policy = -1, rtprio = 0;
    int field;

    if (prio)
        *prio = 0;
    /* el nombre va entre paréntesis y puede llevar espacios: contar desde el último ')' */
    if (!stat || !(p = strrchr(stat, ')')))
        return -1;
    p++;
    /* tras ')' empieza el campo 3 (estado); rt_priority es el 40 y policy el 41 */
    for (field = 3; field <= 41; field++) {
        long v;
        while (*p == ' ')
            p++;
        if (!*p)
            return -1;
        v = strtol(p, &end, 10);
        if (field == 40)
            rtprio = v;
        if (field == 41)
            policy = v;
        while (*p && *p != ' ')
            p++;
    }
    if (policy < 0)
        return -1;
    if (policy == 1 || policy == 2) {   /* SCHED_FIFO, SCHED_RR */
        if (prio)
            *prio = (int)rtprio;
        return 1;
    }
    return 0;
}

int atlas_rt_conf_lacks_rt(const char *conf)
{
    const char *p = conf;

    if (!conf)
        return 0;
    while (*p) {
        const char *eol = strchr(p, '\n');
        size_t len = eol ? (size_t)(eol - p) : strlen(p);
        const char *hash = memchr(p, '#', len);
        const char *hit = memmem(p, hash ? (size_t)(hash - p) : len, "module-rt", 9);
        if (hit)
            return 0;
        p += len + (eol ? 1 : 0);
    }
    return 1;
}

static double num_member(JsonObject *o, const char *k, double def)
{
    JsonNode *n;
    if (!o || !json_object_has_member(o, k))
        return def;
    n = json_object_get_member(o, k);
    if (!JSON_NODE_HOLDS_VALUE(n))
        return def;
    return json_node_get_double(n);
}

static int in_order(JsonObject *input, const char *prefix, char *name, size_t n)
{
    JsonArray *order;
    guint i;

    if (!json_object_has_member(input, "plugins_order"))
        return 0;
    order = json_object_get_array_member(input, "plugins_order");
    for (i = 0; order && i < json_array_get_length(order); i++) {
        const char *s = json_array_get_string_element(order, i);
        if (s && !strncmp(s, prefix, strlen(prefix))) {
            snprintf(name, n, "%s", s);
            return 1;
        }
    }
    return 0;
}

static void append(char *buf, size_t n, const char *sep, const char *text)
{
    size_t l = strlen(buf);
    snprintf(buf + l, n > l ? n - l : 0, "%s%s", l ? sep : "", text);
}

int atlas_rt_mic_preset_check(const char *json, char *detail, size_t dn, char *fix, size_t fn)
{
    JsonParser *p;
    JsonObject *root, *input;
    char name[64], t[200];
    int issues = 0;

    if (dn)
        detail[0] = '\0';
    if (fn)
        fix[0] = '\0';
    if (!json)
        return -1;
    p = json_parser_new();
    if (!json_parser_load_from_data(p, json, -1, NULL) || !JSON_NODE_HOLDS_OBJECT(json_parser_get_root(p))) {
        g_object_unref(p);
        return -1;
    }
    root = json_node_get_object(json_parser_get_root(p));
    input = json_object_has_member(root, "input") ? json_object_get_object_member(root, "input") : NULL;
    if (!input) {
        g_object_unref(p);
        return -1;
    }
    /* DeepFilterNet: con un límite alto también se come la voz suave
     * (60 dB borró el 43 % de la voz el 22-12-2026; 20 dB, nada) */
    if (in_order(input, "deepfilternet", name, sizeof(name)) && json_object_has_member(input, name)) {
        double att = num_member(json_object_get_object_member(input, name), "attenuation-limit", 100);
        if (att > 30) {
            snprintf(t, sizeof(t), _("DeepFilterNet atenúa hasta %.0f dB y borra las partes suaves de la voz"), att);
            append(detail, dn, "; ", t);
            append(fix, fn, "; ", _("DeepFilterNet: límite de atenuación 20 dB"));
            issues++;
        }
    }
    /* puerta de ruido: umbral alto + reducción fuerte = palabras cortadas */
    if (in_order(input, "gate", name, sizeof(name)) && json_object_has_member(input, name)) {
        JsonObject *g = json_object_get_object_member(input, name);
        double thr = num_member(g, "curve-threshold", -24), red = num_member(g, "reduction", -24);
        if (thr > -55 && red < -9) {
            snprintf(t, sizeof(t), _("la puerta de ruido corta por debajo de %.0f dB (reducción %.0f dB)"), thr, red);
            append(detail, dn, "; ", t);
            append(fix, fn, "; ", _("puerta: umbral -60 dB y reducción -6 dB"));
            issues++;
        }
    }
    g_object_unref(p);
    return issues;
}

int atlas_rt_dfn_underruns_bad(int count_7d)
{
    return count_7d >= 5;
}

/* ============================================================ con E/S */

int atlas_rt_process_is_rt(int pid, int *prio)
{
    char path[64];
    DIR *d;
    struct dirent *e;
    int any = 0, seen = 0, best = 0;

    if (prio)
        *prio = 0;
    if (pid <= 0)
        return -1;
    snprintf(path, sizeof(path), "/proc/%d/task", pid);
    if (!(d = opendir(path)))
        return -1;
    while ((e = readdir(d))) {
        char sp[96], buf[1024];
        FILE *f;
        int pr = 0;
        size_t len;
        if (e->d_name[0] == '.')
            continue;
        snprintf(sp, sizeof(sp), "/proc/%d/task/%s/stat", pid, e->d_name);
        if (!(f = fopen(sp, "r")))
            continue;
        len = fread(buf, 1, sizeof(buf) - 1, f);
        fclose(f);
        buf[len] = '\0';
        switch (atlas_rt_stat_is_rt(buf, &pr)) {
        case 1:
            any = 1;
            if (pr > best)
                best = pr;
            /* fallthrough */
        case 0:
            seen = 1;
            break;
        default:
            break;
        }
    }
    closedir(d);
    if (prio)
        *prio = best;
    return seen ? any : -1;
}

/* Procesos propios con ese nombre (comm). */
static int pids_by_comm(const char *comm, int *out, int max)
{
    DIR *d = opendir("/proc");
    struct dirent *e;
    int n = 0;
    uid_t me = getuid();

    if (!d)
        return 0;
    while ((e = readdir(d)) && n < max) {
        char path[64], name[64] = "", *txt, *u;
        FILE *f;
        int uid_ok = 0;
        if (!isdigit((unsigned char)e->d_name[0]))
            continue;
        snprintf(path, sizeof(path), "/proc/%s/comm", e->d_name);
        if (!(f = fopen(path, "r")))
            continue;
        if (fgets(name, sizeof(name), f))
            name[strcspn(name, "\n")] = '\0';
        fclose(f);
        if (strcmp(name, comm))
            continue;
        /* solo los del usuario */
        snprintf(path, sizeof(path), "/proc/%s/status", e->d_name);
        if ((txt = atlas_read_file(path, 8192))) {
            u = strstr(txt, "\nUid:");
            uid_ok = u && (uid_t)strtoul(u + 5, NULL, 10) == me;
            free(txt);
        }
        if (!uid_ok)
            continue;
        out[n++] = atoi(e->d_name);
    }
    closedir(d);
    return n;
}

static const char *pstr(JsonObject *props, const char *k)
{
    JsonNode *n;
    if (!props || !json_object_has_member(props, k))
        return "";
    n = json_object_get_member(props, k);
    if (!JSON_NODE_HOLDS_VALUE(n) || json_node_get_value_type(n) != G_TYPE_STRING)
        return "";
    return json_node_get_string(n);
}

static JsonArray *pactl_list(const char *what, JsonParser **parser)
{
    char *json = NULL;
    JsonArray *arr = NULL;

    *parser = NULL;
    if (atlas_runl(&json, 4000, "pactl", "-f", "json", "list", what, NULL) != 0) {
        free(json);
        return NULL;
    }
    *parser = json_parser_new();
    if (json_parser_load_from_data(*parser, json, -1, NULL) && JSON_NODE_HOLDS_ARRAY(json_parser_get_root(*parser)))
        arr = json_node_get_array(json_parser_get_root(*parser));
    free(json);
    return arr;
}

static int node_int(JsonObject *o, const char *k)
{
    JsonNode *n = o && json_object_has_member(o, k) ? json_object_get_member(o, k) : NULL;
    if (!n || !JSON_NODE_HOLDS_VALUE(n))
        return -1;
    if (json_node_get_value_type(n) == G_TYPE_STRING)
        return atoi(json_node_get_string(n));
    return (int)json_node_get_int(n);
}

static int add_user(AtlasRtUser *out, int n, int max, const char *binary, const char *via, int pid, int mic)
{
    int i;
    if (pid <= 0 || !binary || !*binary || n >= max)
        return n;
    for (i = 0; i < n; i++)
        if (!strcmp(out[i].binary, binary) && out[i].pid == pid) {
            out[i].mic |= mic;
            return n;
        }
    memset(&out[n], 0, sizeof(out[n]));
    snprintf(out[n].binary, sizeof(out[n].binary), "%s", binary);
    snprintf(out[n].via, sizeof(out[n].via), "%s", via ? via : "");
    out[n].pid = pid;
    out[n].mic = mic;
    out[n].rt = atlas_rt_process_is_rt(pid, &out[n].rt_prio);
    return n + 1;
}

/* Lo que suena o graba: por cliente, el proceso que hace el trabajo. */
static int stream_users(const char *what, int mic, JsonArray *clients, int pulse_pid, AtlasRtUser *out, int n, int max)
{
    JsonParser *p;
    JsonArray *arr = pactl_list(what, &p);
    guint i, k;

    for (i = 0; arr && i < json_array_get_length(arr); i++) {
        JsonObject *o = json_array_get_object_element(arr, i);
        int client = node_int(o, "client");
        JsonObject *sprops = json_object_has_member(o, "properties") ? json_object_get_object_member(o, "properties")
                                                                      : NULL;
        if (json_object_has_member(o, "corked") && json_object_get_boolean_member(o, "corked"))
            continue;
        /* node.passive: solo escucha (visualizadores, medidores, el detector de voz de Atlas). Si se retrasa
         * no corta lo que suena ni lo que oye la otra persona; y pw-record no puede tener tiempo real. */
        if (!strcmp(pstr(sprops, "node.passive"), "true"))
            continue;
        for (k = 0; clients && client >= 0 && k < json_array_get_length(clients); k++) {
            JsonObject *c = json_array_get_object_element(clients, k);
            JsonObject *props;
            const char *bin, *api;
            if (node_int(c, "index") != client)
                continue;
            props = json_object_has_member(c, "properties") ? json_object_get_object_member(c, "properties") : NULL;
            bin = pstr(props, "application.process.binary");
            api = pstr(props, "client.api");
            if (!strcmp(bin, "pactl") || !strcmp(bin, "audio-profile") || !strcmp(bin, "easyeffects"))
                break;   /* EasyEffects se mira aparte; pactl/Atlas son de paso */
            if (!strcmp(api, "pipewire-pulse"))
                n = add_user(out, n, max, bin, "pipewire-pulse", pulse_pid, mic);
            else
                n = add_user(out, n, max, bin, "", atoi(pstr(props, "application.process.id")), mic);
            break;
        }
    }
    if (p)
        g_object_unref(p);
    return n;
}

int atlas_rt_users(AtlasRtUser *out, int max)
{
    JsonParser *cp;
    JsonArray *clients;
    int pids[8], np, i, n = 0, pulse_pid = 0;

    np = pids_by_comm("pipewire-pulse", pids, 8);
    if (np > 0)
        pulse_pid = pids[0];
    clients = pactl_list("clients", &cp);
    n = stream_users("sink-inputs", 0, clients, pulse_pid, out, n, max);
    n = stream_users("source-outputs", 1, clients, pulse_pid, out, n, max);
    if (cp)
        g_object_unref(cp);
    /* EasyEffects procesa la música y el micrófono */
    np = pids_by_comm("easyeffects", pids, 8);
    for (i = 0; i < np; i++)
        n = add_user(out, n, max, "easyeffects", "", pids[i], 1);
    np = pids_by_comm("pipewire", pids, 8);
    for (i = 0; i < np; i++)
        n = add_user(out, n, max, "pipewire", "", pids[i], 0);
    return n;
}

void atlas_rt_stale_confs(char *list, size_t n)
{
    static const char *const names[] = { "client.conf", "client-rt.conf", "pipewire.conf", "pipewire-pulse.conf",
                                         "jack.conf", NULL };
    const char *home = getenv("HOME");
    const char *xdg = getenv("XDG_CONFIG_HOME");
    char dirs[2][PATH_MAX];
    int d, i;

    if (n)
        list[0] = '\0';
    snprintf(dirs[0], sizeof(dirs[0]), "/etc/pipewire");
    if (xdg && *xdg)
        snprintf(dirs[1], sizeof(dirs[1]), "%s/pipewire", xdg);
    else
        snprintf(dirs[1], sizeof(dirs[1]), "%s/.config/pipewire", home ? home : "");
    for (d = 0; d < 2; d++)
        for (i = 0; names[i]; i++) {
            char path[PATH_MAX + 32], *txt;
            snprintf(path, sizeof(path), "%s/%s", dirs[d], names[i]);
            txt = atlas_read_file(path, 1 << 20);
            if (txt && atlas_rt_conf_lacks_rt(txt))
                append(list, n, " ", path);
            free(txt);
        }
}

void atlas_rt_fix_hint(const char *stale, char *fix, size_t n)
{
    char *limits = atlas_read_file("/proc/self/limits", 8192);
    int rtprio = -1, rtkit_on;
    char *st = NULL;

    if (limits) {
        char *l = strstr(limits, "Max realtime priority");
        if (l)
            rtprio = atoi(l + strlen("Max realtime priority") + strspn(l + strlen("Max realtime priority"), " "));
        free(limits);
    }
    atlas_runl(&st, 3000, "systemctl", "is-active", "rtkit-daemon.service", NULL);
    rtkit_on = st && !strncmp(st, "active", 6);
    free(st);
    if (stale && *stale) {
        /* las de /etc con sudo; las de tu carpeta, sin él */
        char etc[512] = "", mine[512] = "", copy[512], *tok, *save = NULL;
        snprintf(copy, sizeof(copy), "%s", stale);
        for (tok = strtok_r(copy, " ", &save); tok; tok = strtok_r(NULL, " ", &save))
            append(!strncmp(tok, "/etc/", 5) ? etc : mine, sizeof(etc), " ", tok);
        snprintf(fix, n, _("configuración vieja sin el módulo de tiempo real:%s%s%s%s%s ; luego reinicia el programa"),
                 etc[0] ? " sudo mkdir -p /etc/pipewire/viejo && sudo mv " : "", etc,
                 etc[0] ? " /etc/pipewire/viejo/" : "", mine[0] ? (etc[0] ? " ; mv " : " mv ") : "", mine);
        if (mine[0]) {
            size_t l = strlen(fix);
            const char *end = _(" ; luego reinicia el programa");
            if (l > strlen(end))
                fix[l - strlen(end)] = '\0';
            l = strlen(fix);
            snprintf(fix + l, n > l ? n - l : 0, _(" ~/.config/pipewire/viejo/ (créala antes con mkdir)%s"), end);
        }
    }
    else if (rtprio == 0 && !rtkit_on)
        snprintf(fix, n, _("tu usuario no puede usar tiempo real: sudo pacman -S realtime-privileges && "
                 "sudo usermod -aG realtime $USER (y vuelve a iniciar sesión), o sudo systemctl enable --now rtkit-daemon"));
    else
        snprintf(fix, n, _("reinicia el programa (los ajustes de tiempo real se leen al abrirlo); si sigue igual, "
                 "revisa que ~/.config/pipewire/client.conf.d no quite libpipewire-module-rt"));
}

void atlas_rt_watch(void)
{
    static char told[16][96];
    static int ntold;
    AtlasRtUser u[ATLAS_RT_MAX_USERS];
    int n = atlas_rt_users(u, ATLAS_RT_MAX_USERS), i, j;

    for (i = 0; i < n; i++) {
        int already = 0;
        char who[160], body[400];
        if (u[i].rt != 0)
            continue;
        for (j = 0; j < ntold; j++)
            already |= !strcmp(told[j], u[i].binary);
        if (already)
            continue;
        if (ntold < 16)
            snprintf(told[ntold++], sizeof(told[0]), "%s", u[i].binary);
        if (u[i].via[0])
            snprintf(who, sizeof(who), _("%s (a través de %s)"), u[i].binary, u[i].via);
        else
            snprintf(who, sizeof(who), "%s", u[i].binary);
        printf(_("tiempo real: %s procesa el audio SIN tiempo real\n"), who);
        fflush(stdout);
        if (!atlas_conf_bool("watch.notify") || !atlas_have_cmd("notify-send"))
            continue;
        snprintf(body, sizeof(body), _("%s procesa %s sin prioridad de tiempo real: si el equipo trabaja pesado, "
                 "se entrecortará. Actívalo: audio-profile doctor te dice cómo."), who,
                 u[i].mic ? _("el audio y la voz del micrófono") : _("el audio"));
        atlas_runl(NULL, 3000, "notify-send", "-a", "Atlas Audio", "-i", "dialog-warning",
                   _("Audio sin tiempo real"), body, NULL);
    }
}
