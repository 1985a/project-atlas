#define _GNU_SOURCE
#include <dirent.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

#include "atlas.h"
#include "atlas_i18n.h"
#include "atlas_auto.h"
#include "atlas_dsp.h"
#include "atlas_ee.h"
#include "atlas_smartvol.h"

/* ================================================================ puro */

int atlas_sv_mode_parse(const char *s)
{
    if (!s)
        return -1;
    if (!strcmp(s, "normal"))
        return ATLAS_SV_NORMAL;
    if (!strcmp(s, "loud") || !strcmp(s, "fuerte"))
        return ATLAS_SV_LOUD;
    if (!strcmp(s, "night") || !strcmp(s, "noche"))
        return ATLAS_SV_NIGHT;
    return -1;
}

const char *atlas_sv_mode_name(int mode)
{
    return mode == ATLAS_SV_LOUD ? "loud" : mode == ATLAS_SV_NIGHT ? "night" : "normal";
}

/* Medido con el compresor de LSP en un null-sink (23-12, ruido rosa por
 * escalones de -70 a -3 dBFS). Normal con nivel 74: -70→-47, -20→-21,
 * -3→-15 antes de la compensación. Como en el chip, el nivel solo cuenta en
 * Normal (Fuerte y Noche tienen valores fijos). */
void atlas_sv_params(int mode, int level, AtlasSvParams *p)
{
    if (level < 0)
        level = 0;
    if (level > 100)
        level = 100;
    p->ratio_up = 4.0;
    switch (mode) {
    case ATLAS_SV_LOUD:
        p->threshold = -16.0, p->boost = 26.0, p->ratio_down = 4.0;
        p->attack = 15.0, p->release = 400.0, p->makeup = 6.0, p->ceiling = -1.0;
        break;
    case ATLAS_SV_NIGHT:
        p->threshold = -24.0, p->boost = 18.0, p->ratio_down = 8.0;
        p->attack = 10.0, p->release = 300.0, p->makeup = 0.0, p->ceiling = -3.0;
        break;
    default:
        p->threshold = -20.0, p->boost = level * 0.3, p->ratio_down = 3.0;
        p->attack = 20.0, p->release = 500.0, p->makeup = 4.0, p->ceiling = -1.0;
        break;
    }
}

static void set_d(JsonObject *o, const char *k, double v)
{
    json_object_set_double_member(o, k, v);
}

static JsonObject *stage_up(const AtlasSvParams *p, int active)
{
    JsonObject *o = json_object_new(), *sc = json_object_new();
    json_object_set_boolean_member(o, "bypass", !active);
    json_object_set_string_member(o, "mode", "Boosting");
    set_d(o, "threshold", p->threshold);
    set_d(o, "ratio", p->ratio_up);
    set_d(o, "boost-amount", p->boost);
    set_d(o, "attack", p->attack);
    set_d(o, "release", p->release);
    set_d(o, "makeup", 0.0);
    json_object_set_string_member(sc, "mode", "RMS");
    json_object_set_object_member(o, "sidechain", sc);
    return o;
}

static JsonObject *stage_down(const AtlasSvParams *p, int active)
{
    JsonObject *o = json_object_new(), *sc = json_object_new();
    json_object_set_boolean_member(o, "bypass", !active);
    json_object_set_string_member(o, "mode", "Downward");
    set_d(o, "threshold", p->threshold);
    set_d(o, "ratio", p->ratio_down);
    set_d(o, "attack", p->attack);
    set_d(o, "release", p->release);
    set_d(o, "makeup", p->makeup);
    json_object_set_string_member(sc, "mode", "RMS");
    json_object_set_object_member(o, "sidechain", sc);
    return o;
}

static JsonObject *stage_limiter(const AtlasSvParams *p, int active)
{
    JsonObject *o = json_object_new();
    json_object_set_boolean_member(o, "bypass", !active);
    set_d(o, "threshold", p->ceiling);
    set_d(o, "attack", 2.0);
    set_d(o, "release", 20.0);
    set_d(o, "lookahead", 2.0);
    return o;
}

static int is_sv_stage(const char *s)
{
    return s && (!strcmp(s, ATLAS_SV_UP) || !strcmp(s, ATLAS_SV_DOWN) || !strcmp(s, ATLAS_SV_LIMITER));
}

/* compara dos objetos JSON por su texto (pequeños: unas pocas claves) */
static int same_object(JsonObject *a, JsonObject *b)
{
    JsonNode *na = json_node_new(JSON_NODE_OBJECT), *nb = json_node_new(JSON_NODE_OBJECT);
    gchar *ta, *tb;
    int same;
    json_node_set_object(na, a);
    json_node_set_object(nb, b);
    ta = json_to_string(na, FALSE);
    tb = json_to_string(nb, FALSE);
    same = !strcmp(ta, tb);
    g_free(ta);
    g_free(tb);
    json_node_unref(na);
    json_node_unref(nb);
    return same;
}

int atlas_sv_inject(JsonObject *output, const AtlasSvParams *p, int active)
{
    static const char *const names[] = { ATLAS_SV_UP, ATLAS_SV_DOWN, ATLAS_SV_LIMITER };
    JsonArray *order, *next;
    JsonObject *want[3];
    guint i;
    int k, changed = 0, tail_ok;

    if (!output || !json_object_has_member(output, "plugins_order") ||
        !JSON_NODE_HOLDS_ARRAY(json_object_get_member(output, "plugins_order")))
        return -1;
    order = json_object_get_array_member(output, "plugins_order");
    /* las tres van al final y en este orden: los tuyos quedan delante */
    tail_ok = json_array_get_length(order) >= 3;
    for (k = 0; tail_ok && k < 3; k++) {
        const char *s = json_array_get_string_element(order, json_array_get_length(order) - 3 + k);
        tail_ok = s && !strcmp(s, names[k]);
    }
    for (i = 0; tail_ok && i + 3 < json_array_get_length(order); i++)
        tail_ok = !is_sv_stage(json_array_get_string_element(order, i));
    if (!tail_ok) {
        next = json_array_new();
        for (i = 0; i < json_array_get_length(order); i++) {
            const char *s = json_array_get_string_element(order, i);
            if (s && !is_sv_stage(s))
                json_array_add_string_element(next, s);
        }
        for (k = 0; k < 3; k++)
            json_array_add_string_element(next, names[k]);
        json_object_set_array_member(output, "plugins_order", next);
        changed = 1;
    }
    want[0] = stage_up(p, active);
    want[1] = stage_down(p, active);
    want[2] = stage_limiter(p, active);
    for (k = 0; k < 3; k++) {
        if (json_object_has_member(output, names[k]) &&
            JSON_NODE_HOLDS_OBJECT(json_object_get_member(output, names[k])) &&
            same_object(json_object_get_object_member(output, names[k]), want[k])) {
            json_object_unref(want[k]);
            continue;
        }
        json_object_set_object_member(output, names[k], want[k]);   /* se queda con want[k] */
        changed = 1;
    }
    return changed;
}

int atlas_sv_inject_text(const char *json, const AtlasSvParams *p, int active, char **out)
{
    JsonParser *parser = json_parser_new();
    JsonNode *root;
    JsonObject *o;
    int r = -1;

    *out = NULL;
    if (!json || !json_parser_load_from_data(parser, json, -1, NULL))
        goto done;
    root = json_parser_get_root(parser);
    if (!root || !JSON_NODE_HOLDS_OBJECT(root) || !json_object_has_member(json_node_get_object(root), "output"))
        goto done;
    o = json_object_get_object_member(json_node_get_object(root), "output");
    r = atlas_sv_inject(o, p, active);
    if (r == 1) {
        JsonGenerator *g = json_generator_new();
        json_generator_set_pretty(g, TRUE);
        json_generator_set_indent(g, 4);
        json_generator_set_root(g, root);
        *out = json_generator_to_data(g, NULL);
        g_object_unref(g);
    }
done:
    g_object_unref(parser);
    return r;
}

int atlas_sv_is_game(const char *profile)
{
    static const char *const games[] = { "gaming", "retro", "fps", "racing", "adventure", NULL };
    int i;
    for (i = 0; profile && games[i]; i++)
        if (!strcmp(profile, games[i]))
            return 1;
    return 0;
}

/* ================================================================ motor */

/* Tarjeta ALSA del sink por el que sale EasyEffects (o el sink por defecto). */
static int output_card(void)
{
    char use_def[16] = "", dev[256] = "", *def = NULL, *json = NULL;
    const char *sink;
    JsonParser *p;
    int card = -1;
    guint i;

    atlas_ee_config_get("StreamOutputs", "useDefaultOutputDevice", use_def, sizeof(use_def));
    atlas_ee_config_get("StreamOutputs", "outputDevice", dev, sizeof(dev));
    if (strcmp(use_def, "false") != 0 || !dev[0]) {
        if (atlas_runl(&def, 3000, "pactl", "get-default-sink", NULL) != 0 || !def) {
            free(def);
            return -1;
        }
        def[strcspn(def, "\n")] = '\0';
        sink = def;
    } else {
        sink = dev;
    }
    if (!strcmp(sink, "easyeffects_sink") && dev[0])
        sink = dev;   /* el sink de EasyEffects no es la tarjeta: la que use él */
    if (atlas_runl(&json, 4000, "pactl", "-f", "json", "list", "sinks", NULL) != 0 || !json) {
        free(def);
        free(json);
        return -1;
    }
    p = json_parser_new();
    if (json_parser_load_from_data(p, json, -1, NULL) && JSON_NODE_HOLDS_ARRAY(json_parser_get_root(p))) {
        JsonArray *a = json_node_get_array(json_parser_get_root(p));
        for (i = 0; i < json_array_get_length(a); i++) {
            JsonObject *o = json_array_get_object_element(a, i), *props;
            if (!json_object_has_member(o, "name") || strcmp(json_object_get_string_member(o, "name"), sink))
                continue;
            props = json_object_has_member(o, "properties") ? json_object_get_object_member(o, "properties") : NULL;
            if (props && json_object_has_member(props, "alsa.card")) {
                JsonNode *n = json_object_get_member(props, "alsa.card");
                card = json_node_get_value_type(n) == G_TYPE_STRING ? atoi(json_node_get_string(n))
                                                                     : (int)json_node_get_int(n);
            }
            break;
        }
    }
    g_object_unref(p);
    free(def);
    free(json);
    return card;
}

static int card_has_hw_sv(int card)
{
    static int cached_card = -2, cached = 0;
    char c[16], name[96];
    if (card < 0)
        return 0;
    if (card == cached_card)
        return cached;
    snprintf(c, sizeof(c), "%d", card);
    snprintf(name, sizeof(name), "name=%s", ATLAS_SV_HW_SWITCH);
    cached = atlas_runl(NULL, 3000, "amixer", "-q", "-c", c, "cget", name, NULL) == 0;
    cached_card = card;
    return cached;
}

AtlasSvEngine atlas_sv_engine(int *card)
{
    static long long at;
    static int last_card = -1;
    long long now = atlas_now_ms();
    int c;
    /* varias preguntas seguidas (generar presets) no repiten pactl */
    if (!at || now - at > 2000) {
        last_card = output_card();
        at = now;
    }
    c = last_card;
    if (card)
        *card = c;
    if (!strcmp(atlas_conf_get("smartvol.engine"), "software"))
        return ATLAS_SV_ENGINE_SW;
    return card_has_hw_sv(c) ? ATLAS_SV_ENGINE_HW : ATLAS_SV_ENGINE_SW;
}

static int sw_active_for(AtlasSvEngine e, const char *profile)
{
    return atlas_conf_bool("smartvol.enabled") && e == ATLAS_SV_ENGINE_SW && !atlas_sv_is_game(profile);
}

int atlas_sv_software_active(const char *profile)
{
    return sw_active_for(atlas_sv_engine(NULL), profile);
}

void atlas_sv_current_params(AtlasSvParams *p)
{
    int mode = atlas_sv_mode_parse(atlas_conf_get("smartvol.mode"));
    atlas_sv_params(mode < 0 ? ATLAS_SV_NORMAL : mode, atlas_conf_int("smartvol.level"), p);
}

static const char *current_profile(void)
{
    static AtlasAutoState s;
    atlas_auto_state_load(&s);
    return s.current;
}

/* ============================================================ archivos */

static int ee_presets_dir(char *buf, size_t n)
{
    const char *x = getenv("ATLAS_EE_PRESETS_DIR"), *d = getenv("XDG_DATA_HOME"), *h = getenv("HOME");
    if (x && *x)
        return snprintf(buf, n, "%s", x) < (int)n ? 0 : -1;
    if (d && *d)
        return snprintf(buf, n, "%s/easyeffects/output", d) < (int)n ? 0 : -1;
    return snprintf(buf, n, "%s/.local/share/easyeffects/output", h ? h : "") < (int)n ? 0 : -1;
}

/* En los archivos, las etapas quedan como deben sonar fuera de los juegos:
 * así cualquier carga (EasyEffects al arrancar, o tú desde su ventana) sale
 * bien sin esperar al daemon. Los juegos se ajustan en vivo. */
static int sync_files_with(const AtlasSvParams *p, int active)
{
    char dir[PATH_MAX];
    DIR *d;
    struct dirent *e;
    int changed = 0;

    if (ee_presets_dir(dir, sizeof(dir)) != 0 || !(d = opendir(dir)))
        return 0;
    while ((e = readdir(d))) {
        char path[PATH_MAX + 256], *txt, *out = NULL;
        size_t l = strlen(e->d_name);
        if (strncmp(e->d_name, "Atlas_", 6) || l < 6 || strcmp(e->d_name + l - 5, ".json"))
            continue;
        snprintf(path, sizeof(path), "%s/%s", dir, e->d_name);
        txt = atlas_read_file(path, 4 << 20);
        if (txt && atlas_sv_inject_text(txt, p, active, &out) == 1 && out && atlas_write_file_atomic(path, out) == 0)
            changed++;
        free(txt);
        g_free(out);
    }
    closedir(d);
    return changed;
}

int atlas_sv_sync_files(void)
{
    AtlasSvParams p;
    atlas_sv_current_params(&p);
    return sync_files_with(&p, sw_active_for(atlas_sv_engine(NULL), ""));
}

/* ================================================================ en vivo */

static int ee_send(const char *cmd)
{
    struct sockaddr_un sa = { .sun_family = AF_UNIX };
    const char *x = getenv("ATLAS_EE_SOCKET"), *run = getenv("XDG_RUNTIME_DIR");
    char line[256];
    int fd, len, r = -1;

    if (x && *x)
        snprintf(sa.sun_path, sizeof(sa.sun_path), "%s", x);
    else if (run && *run)
        snprintf(sa.sun_path, sizeof(sa.sun_path), "%s/EasyEffectsServer", run);
    else
        return -1;
    len = snprintf(line, sizeof(line), "%s\n", cmd);
    if (len < 0 || (size_t)len >= sizeof(line))
        return -1;
    fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0)
        return -1;
    if (connect(fd, (struct sockaddr *)&sa, sizeof(sa)) == 0 && send(fd, line, (size_t)len, MSG_NOSIGNAL) == len)
        r = 0;
    close(fd);
    return r;
}

/* Pregunta con respuesta (espera poco: EasyEffects contesta al momento). */
static int ee_ask(const char *cmd, char *reply, size_t n)
{
    struct sockaddr_un sa = { .sun_family = AF_UNIX };
    const char *x = getenv("ATLAS_EE_SOCKET"), *run = getenv("XDG_RUNTIME_DIR");
    struct timeval tv = { .tv_sec = 0, .tv_usec = 400000 };
    char line[256];
    int fd, len, r = -1;
    ssize_t got;

    if (x && *x)
        snprintf(sa.sun_path, sizeof(sa.sun_path), "%s", x);
    else if (run && *run)
        snprintf(sa.sun_path, sizeof(sa.sun_path), "%s/EasyEffectsServer", run);
    else
        return -1;
    len = snprintf(line, sizeof(line), "%s\n", cmd);
    if ((fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0)) < 0)
        return -1;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    if (connect(fd, (struct sockaddr *)&sa, sizeof(sa)) == 0 && send(fd, line, (size_t)len, MSG_NOSIGNAL) == len &&
        (got = recv(fd, reply, n - 1, 0)) > 0) {
        reply[got] = '\0';
        reply[strcspn(reply, "\r\n")] = '\0';
        r = 0;
    }
    close(fd);
    return r;
}

int atlas_sv_loaded_preset(char *name, size_t n)
{
    return ee_ask("get_last_loaded_preset:output", name, n);
}

/* Si el preset cargado es de Atlas pero EasyEffects lo cargó antes de que
 * llevara las etapas, se vuelve a cargar (EasyEffects no relee el archivo). */
static int reload_if_missing(void)
{
    char name[128], reply[64], cmd[200];
    if (ee_ask("get_last_loaded_preset:output", name, sizeof(name)) != 0 || strncmp(name, "Atlas_", 6) ||
        !atlas_safe_name(name))
        return 0;
    if (ee_ask("get_property:output:compressor:90:bypass", reply, sizeof(reply)) == 0 &&
        strncmp(reply, "error", 5) != 0)
        return 0;   /* ya las tiene */
    snprintf(cmd, sizeof(cmd), "load_preset:output:%s", name);
    if (ee_send(cmd) == 0) {
        atlas_sv_preset_loaded();
        printf(_("smartvol: %s recargado para que lleve el nivelador\n"), name);
        fflush(stdout);
        return 1;
    }
    return 0;
}

static int setp(const char *plugin, int idx, const char *key, const char *fmt, double v)
{
    char cmd[200], val[48];
    snprintf(val, sizeof(val), fmt, v);
    snprintf(cmd, sizeof(cmd), "set_property:output:%s:%d:%s:%s", plugin, idx, key, val);
    return ee_send(cmd);
}

static int apply_with(const AtlasSvParams *p, int active)
{
    const char *b = active ? "false" : "true";
    char cmd[128];
    int r = 0, i;
    static const struct { const char *pl; int idx; } st[] = { { "compressor", 90 }, { "compressor", 91 },
                                                              { "limiter", 90 } };
    /* parámetros antes de quitar el bypass: nada suena con valores viejos */
    r |= setp("compressor", 90, "mode", "%.0f", 2);
    r |= setp("compressor", 90, "threshold", "%.2f", p->threshold);
    r |= setp("compressor", 90, "ratio", "%.2f", p->ratio_up);
    r |= setp("compressor", 90, "boostAmount", "%.2f", p->boost);
    r |= setp("compressor", 90, "attack", "%.1f", p->attack);
    r |= setp("compressor", 90, "release", "%.1f", p->release);
    r |= setp("compressor", 91, "mode", "%.0f", 0);
    r |= setp("compressor", 91, "threshold", "%.2f", p->threshold);
    r |= setp("compressor", 91, "ratio", "%.2f", p->ratio_down);
    r |= setp("compressor", 91, "attack", "%.1f", p->attack);
    r |= setp("compressor", 91, "release", "%.1f", p->release);
    r |= setp("compressor", 91, "makeup", "%.2f", p->makeup);
    r |= setp("limiter", 90, "threshold", "%.2f", p->ceiling);
    for (i = 0; i < 3; i++) {
        snprintf(cmd, sizeof(cmd), "set_property:output:%s:%d:bypass:%s", st[i].pl, st[i].idx, b);
        r |= ee_send(cmd);
    }
    return r ? -1 : 0;
}

int atlas_sv_apply_live(const char *profile)
{
    AtlasSvParams p;
    atlas_sv_current_params(&p);
    return apply_with(&p, atlas_sv_software_active(profile));
}

/* ================================================================ daemon */

#define SV_LOAD_SETTLE_MS 700     /* EasyEffects carga el preset en su hilo */
#define SV_LOAD_RECHECK_MS 2500   /* y una segunda vez, por si tardó más */
#define SV_ENGINE_TTL_MS 10000    /* la salida no cambia a cada evento */

static long long loaded_at;
static int load_passes;          /* pasadas pendientes tras una carga */
static char applied[160];        /* lo último que se aplicó en vivo */
static char files_sig[160];      /* lo último que se dejó en los archivos */
static long long engine_at;
static AtlasSvEngine engine_cached = ATLAS_SV_ENGINE_HW;
static char engine_setting[16];

void atlas_sv_preset_loaded(void)
{
    loaded_at = atlas_now_ms();
    load_passes = 2;
}

int atlas_sv_tick(void)
{
    AtlasSvParams p;
    const char *prof = current_profile();
    long long now = atlas_now_ms();
    char sig[160], fsig[160];
    int active, file_active;

    /* la salida se mira cada SV_ENGINE_TTL_MS; un cambio de configuración, al momento */
    if (!engine_at || now - engine_at >= SV_ENGINE_TTL_MS || strcmp(engine_setting, atlas_conf_get("smartvol.engine"))) {
        engine_cached = atlas_sv_engine(NULL);
        engine_at = now;
        snprintf(engine_setting, sizeof(engine_setting), "%s", atlas_conf_get("smartvol.engine"));
    }
    atlas_sv_current_params(&p);
    active = sw_active_for(engine_cached, prof);
    file_active = sw_active_for(engine_cached, "");
    snprintf(fsig, sizeof(fsig), "%d|%.1f|%.1f|%.1f|%.1f|%.1f", file_active, p.threshold, p.boost, p.ratio_down,
             p.makeup, p.ceiling);
    if (strcmp(fsig, files_sig)) {
        int n = sync_files_with(&p, file_active);
        snprintf(files_sig, sizeof(files_sig), "%s", fsig);
        if (n > 0) {
            printf(_("smartvol: %d presets al día (%s)\n"), n, file_active ? "software activo" : _("software en pausa"));
            fflush(stdout);
            reload_if_missing();
        }
    }
    if (load_passes > 0) {
        long long wait = (load_passes == 2 ? SV_LOAD_SETTLE_MS : SV_LOAD_RECHECK_MS) - (now - loaded_at);
        if (wait > 0)
            return (int)wait;
        load_passes--;
        applied[0] = '\0';   /* el preset recién cargado trae lo del archivo */
    }
    snprintf(sig, sizeof(sig), "%d|%s", active, fsig);
    if (strcmp(sig, applied) && apply_with(&p, active) == 0)
        snprintf(applied, sizeof(applied), "%s", sig);
    return load_passes > 0 ? (int)(SV_LOAD_RECHECK_MS - (now - loaded_at)) : 0;
}

/* ================================================================ comando */

static void hw_set(const char *name, const char *value)
{
    char a0[] = "set", a1[96], a2[32];
    char *argv[] = { a0, a1, a2, NULL };
    snprintf(a1, sizeof(a1), "%s", name);
    snprintf(a2, sizeof(a2), "%s", value);
    atlas_cmd_dsp(3, argv);
}

/* valor de un control de la tarjeta: número, 1/0 para on/off; -1 si no se pudo */
static int hw_get(int card, const char *name)
{
    char *out = NULL, c[16], nm[128], *v;
    int r = -1;
    snprintf(c, sizeof(c), "%d", card);
    snprintf(nm, sizeof(nm), "name=%s", name);
    if (atlas_runl(&out, 3000, "amixer", "-c", c, "cget", nm, NULL) == 0 && out && (v = strstr(out, ": values="))) {
        v += 9;
        r = !strncmp(v, "on", 2) ? 1 : !strncmp(v, "off", 3) ? 0 : atoi(v);
    }
    free(out);
    return r;
}

static void status(void)
{
    int card, mode = atlas_sv_mode_parse(atlas_conf_get("smartvol.mode"));
    AtlasSvEngine e = atlas_sv_engine(&card);
    const char *prof = current_profile();
    int on = atlas_conf_bool("smartvol.enabled"), level = atlas_conf_int("smartvol.level");
    static const char *const mode_es[] = { N_("Normal"), N_("Fuerte"), N_("Noche") };

    if (mode < 0)
        mode = ATLAS_SV_NORMAL;
    if (e == ATLAS_SV_ENGINE_HW) {
        /* con el chip, lo que vale es lo que tiene el chip (tu volumes.conf) */
        int sw = hw_get(card, ATLAS_SV_HW_SWITCH), lv = hw_get(card, "FX: Smart Volume Playback Volume");
        int md = hw_get(card, "FX: Smart Volume Setting");
        if (sw >= 0)
            on = sw;
        if (lv >= 0)
            level = lv;
        /* el modo es una lista: amixer da el índice (0 Normal, 1 Loud, 2 Night) */
        if (md >= 0 && md <= 2)
            mode = md;
    }
    if (atlas_json_mode) {
        JsonBuilder *b = json_builder_new();
        json_builder_begin_object(b);
        atlas_json_kv_bool(b, "enabled", on);
        atlas_json_kv_str(b, "engine", e == ATLAS_SV_ENGINE_HW ? "hardware" : "software");
        atlas_json_kv_str(b, "engine_setting", atlas_conf_get("smartvol.engine"));
        atlas_json_kv_str(b, "mode", atlas_sv_mode_name(mode));
        atlas_json_kv_int(b, "level", level);
        atlas_json_kv_int(b, "card", card);
        atlas_json_kv_bool(b, "game_paused", atlas_sv_is_game(prof));
        atlas_json_kv_bool(b, "software_active", sw_active_for(e, prof));
        json_builder_end_object(b);
        atlas_json_print(b);
        return;
    }
    if (e == ATLAS_SV_ENGINE_HW)
        printf(_("Smart Volume        : el de la tarjeta (chip %d), %s\n"), card, on ? _("activado") : _("apagado"));
    else
        printf(_("Smart Volume        : software (%s)%s\n"), on ? _("activado") : _("apagado"),
               !strcmp(atlas_conf_get("smartvol.engine"), "software") ? _(", forzado") : "");
    printf(_("Modo                : %s"), _(mode_es[mode]));
    if (mode == ATLAS_SV_NORMAL)
        printf(_(", nivel %d"), level);
    printf("\n");
    if (on && atlas_sv_is_game(prof))
        printf(_("Ahora               : en pausa (perfil de juego «%s»)\n"), prof);
    if (e == ATLAS_SV_ENGINE_HW)
        printf(_("                      (se guarda en tu volumen, volumes.conf)\n"));
}

static void after_change(void)
{
    if (atlas_sv_sync_files() > 0 && reload_if_missing())
        usleep(900 * 1000);   /* que EasyEffects termine de cargarlo antes de ajustarlo */
    if (atlas_sv_apply_live(current_profile()) != 0)
        printf(_("(EasyEffects no está abierto: se aplicará al abrirlo)\n"));
}

static int usage(void)
{
    fprintf(stderr, _("Uso: audio-profile smartvol [status | on | off | mode normal|loud|night | level 0-100 |\n"
                    "                             engine auto|software]\n"));
    return 2;
}

int atlas_cmd_smartvol(int argc, char **argv)
{
    const char *sub = argc > 0 ? argv[0] : "status";
    int card;
    AtlasSvEngine e;

    if (!strcmp(sub, "status")) {
        status();
        return 0;
    }
    e = atlas_sv_engine(&card);
    if (!strcmp(sub, "on") || !strcmp(sub, "off")) {
        int on = !strcmp(sub, "on");
        if (e == ATLAS_SV_ENGINE_HW)
            hw_set(ATLAS_SV_HW_SWITCH, on ? "on" : "off");
        atlas_conf_set("smartvol.enabled", on ? "yes" : "no");
    } else if (!strcmp(sub, "mode") && argc > 1) {
        int m = atlas_sv_mode_parse(argv[1]);
        static const char *const hw_names[] = { "Normal", "Loud", "Night" };
        if (m < 0)
            return usage();
        if (e == ATLAS_SV_ENGINE_HW)
            hw_set("FX: Smart Volume Setting", hw_names[m]);
        atlas_conf_set("smartvol.mode", atlas_sv_mode_name(m));
    } else if (!strcmp(sub, "level") && argc > 1) {
        char *end;
        long v = strtol(argv[1], &end, 10);
        if (*end || v < 0 || v > 100)
            return usage();
        if (e == ATLAS_SV_ENGINE_HW)
            hw_set("FX: Smart Volume Playback Volume", argv[1]);
        atlas_conf_set("smartvol.level", argv[1]);
    } else if (!strcmp(sub, "engine") && argc > 1) {
        if (!strcmp(argv[1], "software")) {
            if (strcmp(atlas_conf_get("smartvol.engine"), "software") && card_has_hw_sv(card)) {
                /* para comparar: el chip se apaga (no se suman dos) y el de
                 * software empieza con lo que tenía el chip */
                char lv[8];
                int v = hw_get(card, "FX: Smart Volume Playback Volume");
                if (v >= 0) {
                    snprintf(lv, sizeof(lv), "%d", v);
                    atlas_conf_set("smartvol.level", lv);
                }
                atlas_conf_set("smartvol.hw_was", hw_get(card, ATLAS_SV_HW_SWITCH) == 0 ? "off" : "on");
                hw_set(ATLAS_SV_HW_SWITCH, "off");
            }
            atlas_conf_set("smartvol.engine", "software");
        } else if (!strcmp(argv[1], "auto")) {
            int was_sw = !strcmp(atlas_conf_get("smartvol.engine"), "software");
            atlas_conf_set("smartvol.engine", "auto");
            if (was_sw && card_has_hw_sv(card))
                hw_set(ATLAS_SV_HW_SWITCH, strcmp(atlas_conf_get("smartvol.hw_was"), "off") ? "on" : "off");
        } else {
            return usage();
        }
    } else {
        return usage();
    }
    after_change();
    status();
    return 0;
}
