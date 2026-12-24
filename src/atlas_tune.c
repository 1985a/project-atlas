#define _GNU_SOURCE
#include <dirent.h>
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "atlas.h"
#include "atlas_i18n.h"
#include "atlas_eq.h"
#include "atlas_output.h"
#include "atlas_tune.h"

#define TUNE_HP_FILE          "headphones-eq.txt"
#define TUNE_SHIPPED_DIR      "presets/eq/auriculares"   /* en atlas_data_dir() */
#define TUNE_INDEX_FILE       "autoeq-index.md"
#define TUNE_INDEX_URL        "https://raw.githubusercontent.com/jaakkopasanen/AutoEq/master/results/INDEX.md"
#define TUNE_RESULTS_URL      "https://raw.githubusercontent.com/jaakkopasanen/AutoEq/master/results/"
#define TUNE_INDEX_MAX_AGE_S  (7 * 24 * 3600)   /* el índice cambia poco: se renueva cada semana */
#define TUNE_INDEX_MAX_BYTES  (8 * 1024 * 1024)
#define TUNE_CURVE_MAX_BYTES  (64 * 1024)
#define TUNE_NET_TIMEOUT_MS   35000
#define TUNE_SEARCH_MAX       10
#define TUNE_TOKEN_MAX        32
#define TUNE_NORM_POINTS      64
#define TUNE_UA               "audio-profile/" ATLAS_VERSION " ( https://github.com/1985a/project-atlas )"

/* ============================================================ sala */

static const char *skip_space(const char *s)
{
    while (*s && isspace((unsigned char)*s))
        s++;
    return s;
}

int atlas_tune_room_parse(const char *text, AtlasTuneCorrection *c)
{
    char buf[256], *save = NULL, *tok;
    size_t len;

    c->ncuts = 0;
    if (!text)
        return 0;
    text = skip_space(text);
    len = strlen(text);
    while (len && isspace((unsigned char)text[len - 1]))
        len--;
    if (!len || (len == 3 && !strncmp(text, "off", 3)))
        return 0;
    if (len >= sizeof(buf))
        return -1;
    memcpy(buf, text, len);
    buf[len] = '\0';
    for (tok = strtok_r(buf, " \t,", &save); tok; tok = strtok_r(NULL, " \t,", &save)) {
        char *colon = strchr(tok, ':'), *end;
        double hz, db;
        int i;
        if (!colon || c->ncuts >= ATLAS_TUNE_MAX_CUTS)
            goto bad;
        errno = 0;
        hz = strtod(tok, &end);
        if (end != colon || errno || !isfinite(hz) || hz < ATLAS_TUNE_CUT_MIN_HZ || hz > ATLAS_TUNE_CUT_MAX_HZ)
            goto bad;
        db = strtod(colon + 1, &end);
        if (*end || end == colon + 1 || errno || !isfinite(db) || db < ATLAS_TUNE_CUT_MIN_DB || db > -0.5)
            goto bad;
        for (i = 0; i < c->ncuts; i++)
            if (fabs(c->cut_hz[i] - hz) < 1.0)
                goto bad;   /* la misma nota dos veces */
        c->cut_hz[c->ncuts] = hz;
        c->cut_db[c->ncuts] = db;
        c->ncuts++;
    }
    return 0;
bad:
    c->ncuts = 0;
    return -1;
}

void atlas_tune_room_format(const AtlasTuneCorrection *c, char *buf, size_t n)
{
    size_t o = 0;
    int i;

    if (!n)
        return;
    buf[0] = '\0';
    for (i = 0; i < c->ncuts; i++) {
        int w = snprintf(buf + o, n - o, "%s%g:%g", i ? " " : "", c->cut_hz[i], c->cut_db[i]);
        if (w < 0 || (size_t)w >= n - o) {
            buf[o] = '\0';   /* no cabe: se queda lo que entró completo */
            return;
        }
        o += (size_t)w;
    }
}

int atlas_tune_balance_parse(const char *text, double *out)
{
    char *end;
    double v;

    *out = 0.0;
    if (!text || !*(text = skip_space(text)))
        return 0;
    errno = 0;
    v = strtod(text, &end);
    if (end == text || *skip_space(end) || errno || !isfinite(v))
        return -1;
    if (v > ATLAS_TUNE_BALANCE_MAX)
        v = ATLAS_TUNE_BALANCE_MAX;
    if (v < -ATLAS_TUNE_BALANCE_MAX)
        v = -ATLAS_TUNE_BALANCE_MAX;
    *out = round(v * 10.0) / 10.0;
    return 0;
}

/* ===================================================== curvas */

int atlas_tune_graphic_parse(const char *text, double *hz, double *db, int max)
{
    const char *p;
    int n = 0;

    if (!text || !(p = strstr(text, "GraphicEQ:")))
        return -1;
    p += strlen("GraphicEQ:");
    for (;;) {
        char *end;
        double f, g;
        while (*p == ' ' || *p == '\t')
            p++;
        if (!*p || *p == '\n' || *p == '\r')
            break;
        errno = 0;
        f = strtod(p, &end);
        if (end == p || errno || !isfinite(f) || f <= 0.0 || f > 30000.0)
            return -1;
        p = end;
        g = strtod(p, &end);
        if (end == p || errno || !isfinite(g) || fabs(g) > 30.0)
            return -1;
        p = end;
        if (n >= max || (n && f <= hz[n - 1]))
            return -1;
        hz[n] = f;
        db[n] = g;
        n++;
        while (*p == ' ' || *p == '\t')
            p++;
        if (*p == ';')
            p++;
    }
    return n >= 2 ? n : -1;
}

int atlas_tune_graphic_format(const double *hz, const double *db, int n, char *buf, size_t bn)
{
    size_t o;
    int i, w;

    w = snprintf(buf, bn, "GraphicEQ:");
    if (w < 0 || (size_t)w >= bn)
        return -1;
    o = (size_t)w;
    for (i = 0; i < n; i++) {
        w = snprintf(buf + o, bn - o, " %g %.1f%s", hz[i], db[i], i + 1 < n ? ";" : "\n");
        if (w < 0 || (size_t)w >= bn - o)
            return -1;
        o += (size_t)w;
    }
    return 0;
}

int atlas_tune_header(const char *text, const char *field, char *out, size_t n)
{
    size_t fl = strlen(field);
    const char *p = text;

    if (n)
        out[0] = '\0';
    while (p && *p == '#') {          /* solo la cabecera */
        const char *v = skip_space(p + 1), *eol = strchr(p, '\n');
        if (!strncmp(v, field, fl) && v[fl] == ':') {
            v = skip_space(v + fl + 1);
            snprintf(out, n, "%.*s", (int)strcspn(v, "\r\n"), v);
            return *out ? 0 : -1;
        }
        p = eol ? eol + 1 : NULL;
    }
    return -1;
}

double atlas_tune_curve_at(const double *hz, const double *db, int n, double f)
{
    int i;

    if (n <= 0)
        return 0.0;
    if (f <= hz[0])
        return db[0];
    if (f >= hz[n - 1])
        return db[n - 1];
    for (i = 1; i < n; i++)
        if (f <= hz[i]) {
            double t = log(f / hz[i - 1]) / log(hz[i] / hz[i - 1]);
            return db[i - 1] + t * (db[i] - db[i - 1]);
        }
    return db[n - 1];
}

void atlas_tune_average(const double *const *hz, const double *const *db, const int *n, int k, double *out_db)
{
    int i, j;

    if (k <= 0 || n[0] <= 0)
        return;
    for (i = 0; i < n[0]; i++) {
        double sum = 0.0;
        for (j = 0; j < k; j++)
            sum += atlas_tune_curve_at(hz[j], db[j], n[j], hz[0][i]);
        out_db[i] = sum / k;
    }
}

void atlas_tune_normalize(const double *hz, double *db, int n)
{
    double sum = 0.0, mean;
    int i;

    if (n <= 0)
        return;
    for (i = 0; i < TUNE_NORM_POINTS; i++)
        sum += atlas_tune_curve_at(hz, db, n, 100.0 * pow(100.0, (double)i / (TUNE_NORM_POINTS - 1)));
    mean = sum / TUNE_NORM_POINTS;
    for (i = 0; i < n; i++)
        db[i] -= mean;
}

double atlas_tune_at(const AtlasTuneCorrection *c, double hz)
{
    double db = 0.0;
    int i;

    if (!c)
        return 0.0;
    if (c->npoints >= 2)
        db += atlas_tune_curve_at(c->hz, c->db, c->npoints, hz);
    for (i = 0; i < c->ncuts; i++)
        db += atlas_eq_peaking_db(c->cut_hz[i], c->cut_db[i], ATLAS_TUNE_CUT_Q, hz);
    return db;
}

int atlas_tune_active(const AtlasTuneCorrection *c)
{
    return c && (c->ncuts > 0 || c->npoints >= 2 || fabs(c->balance) >= 0.05 || c->crossfeed);
}

/* ===================================================== índice de AutoEq */

int atlas_tune_index_line(const char *line, AtlasTuneEntry *e)
{
    const char *name, *name_end, *path, *path_end, *src, *src_end;
    size_t nl, pl, sl;

    memset(e, 0, sizeof(*e));
    if (strncmp(line, "- [", 3))
        return -1;
    name = line + 3;
    if (!(name_end = strstr(name, "](./")))
        return -1;
    path = name_end + 4;
    /* la ruta va codificada (sin espacios), pero puede llevar paréntesis */
    if (!(path_end = strstr(path, ") by ")))
        return -1;
    src = path_end + 5;
    src_end = strstr(src, " on ");
    if (!src_end)
        src_end = src + strcspn(src, "\r\n");
    nl = (size_t)(name_end - name);
    pl = (size_t)(path_end - path);
    sl = (size_t)(src_end - src);
    if (!nl || !pl || !sl || nl >= sizeof(e->name) || pl >= sizeof(e->path) || sl >= sizeof(e->source))
        return -1;
    memcpy(e->name, name, nl);
    memcpy(e->path, path, pl);
    memcpy(e->source, src, sl);
    /* la ruta acaba en una URL: solo caracteres que no rompen la dirección */
    for (const char *p = e->path; *p; p++)
        if (!isalnum((unsigned char)*p) && !strchr("%-._~/()&,'+!", *p))
            return -1;
    if (strstr(e->path, ".."))
        return -1;
    return 0;
}

/* Minúsculas y solo letras y números; tokens separados por un espacio. */
static void normalize_name(const char *in, char *out, size_t n)
{
    size_t o = 0;
    int sep = 1;

    for (; *in && o + 1 < n; in++) {
        unsigned char ch = (unsigned char)*in;
        if (isalnum(ch)) {
            out[o++] = (char)tolower(ch);
            sep = 0;
        } else if (!sep) {
            out[o++] = ' ';
            sep = 1;
        }
    }
    while (o && out[o - 1] == ' ')
        o--;
    out[o] = '\0';
}

/* Quita los espacios; starts[i] = 1 si en out[i] empieza una palabra. */
static void compact(const char *norm, char *out, char *starts, size_t n)
{
    size_t o = 0;
    int word_start = 1;

    for (; *norm && o + 1 < n; norm++) {
        if (*norm == ' ') {
            word_start = 1;
            continue;
        }
        if (starts)
            starts[o] = (char)word_start;
        out[o++] = *norm;
        word_start = 0;
    }
    out[o] = '\0';
}

/* ¿Aparece t en hay empezando donde empieza una palabra? */
static int found_at_word(const char *hay, const char *starts, const char *t)
{
    const char *p = hay;
    while ((p = strstr(p, t))) {
        if (starts[p - hay])
            return 1;
        p++;
    }
    return 0;
}

/* Distancia de edición con transposiciones (Damerau, versión OSA). */
static int edit_distance(const char *a, const char *b)
{
    int la = (int)strlen(a), lb = (int)strlen(b), i, j;
    int d[TUNE_TOKEN_MAX + 1][TUNE_TOKEN_MAX + 1];

    if (la > TUNE_TOKEN_MAX || lb > TUNE_TOKEN_MAX)
        return TUNE_TOKEN_MAX;
    for (i = 0; i <= la; i++)
        d[i][0] = i;
    for (j = 0; j <= lb; j++)
        d[0][j] = j;
    for (i = 1; i <= la; i++)
        for (j = 1; j <= lb; j++) {
            int cost = a[i - 1] != b[j - 1], v = d[i - 1][j] + 1;
            if (d[i][j - 1] + 1 < v)
                v = d[i][j - 1] + 1;
            if (d[i - 1][j - 1] + cost < v)
                v = d[i - 1][j - 1] + cost;
            if (i > 1 && j > 1 && a[i - 1] == b[j - 2] && a[i - 2] == b[j - 1] && d[i - 2][j - 2] + 1 < v)
                v = d[i - 2][j - 2] + 1;
            d[i][j] = v;
        }
    return d[la][lb];
}

int atlas_tune_name_score(const char *query, const char *name)
{
    char qn[160], nn[160], qc[160], nc[160], ns_starts[160], qtok[160], ntok[160];
    char *qs = NULL, *t;
    int all = 1, at_word = 1, dist = 0, extra;

    if (!query || !name)
        return 0;
    normalize_name(query, qn, sizeof(qn));
    normalize_name(name, nn, sizeof(nn));
    compact(qn, qc, NULL, sizeof(qc));
    compact(nn, nc, ns_starts, sizeof(nc));
    if (!qc[0] || !nc[0])
        return 0;
    if (!strcmp(qc, nc))
        return 1000;
    extra = (int)strlen(nc) - (int)strlen(qc);
    if (extra < 0)
        extra = 0;
    /* cada palabra escrita aparece en el nombre ("hd600" en "sennheiser hd 600");
     * mejor si empieza donde empieza una palabra ("ah-d600" contiene "hd600",
     * pero no es lo que se busca) */
    snprintf(qtok, sizeof(qtok), "%s", qn);
    for (t = strtok_r(qtok, " ", &qs); t; t = strtok_r(NULL, " ", &qs)) {
        if (!strstr(nc, t))
            all = 0;
        else if (!found_at_word(nc, ns_starts, t))
            at_word = 0;
    }
    if (all)
        return (at_word ? 500 : 300) - (extra > 100 ? 100 : extra);
    /* letras cambiadas: cada palabra se parece a alguna del nombre */
    snprintf(qtok, sizeof(qtok), "%s", qn);
    for (t = strtok_r(qtok, " ", &qs); t; t = strtok_r(NULL, " ", &qs)) {
        int len = (int)strlen(t), allowed = len >= 7 ? 2 : len >= 4 ? 1 : 0, best = TUNE_TOKEN_MAX;
        char *ns = NULL, *u;
        if (strstr(nc, t))
            continue;
        snprintf(ntok, sizeof(ntok), "%s", nn);
        for (u = strtok_r(ntok, " ", &ns); u; u = strtok_r(NULL, " ", &ns)) {
            int dd = edit_distance(t, u);
            if (dd < best)
                best = dd;
        }
        if (best > allowed)
            return 0;
        dist += best;
    }
    {
        int s = 200 - 20 * dist - (extra > 100 ? 100 : extra);
        return s > 1 ? s : 1;
    }
}

int atlas_tune_source_rank(const char *source)
{
    static const char *order[] = { "oratory1990", "crinacle", "Rtings", "Innerfidelity", "Super Review", NULL };
    int i;

    for (i = 0; order[i]; i++)
        if (!strcasecmp(source, order[i]))
            return i;
    return 10;
}

/* ===================================================== graves dobles */

#define TUNE_XOVER_MIN_HZ 80    /* por debajo, los satélites de 2" no llegan */
#define TUNE_XOVER_MAX_HZ 150   /* por encima, el subwoofer se oye de dónde viene */

int atlas_tune_xover_hz(long value)
{
    return (int)((value + 1) * 10);
}

static int is_on(const char *v)
{
    return v && !strncmp(v, "on", 2);
}

static int has_lfe(const char *cfg)
{
    return cfg && strcmp(cfg, "2.0") && strcmp(cfg, "4.0");
}

int atlas_tune_xbass_effective(const char *xbass_switch, const char *output_select, const char *channel_cfg)
{
    if (!is_on(xbass_switch))
        return 0;
    return (output_select && !strncmp(output_select, "Headphone", 9)) || !has_lfe(channel_cfg);
}

int atlas_tune_bass_management(const char *output_select, const char *channel_cfg, const char *full_front,
                               const char *redirect, long xover, long xbass_xover, char *what, size_t n)
{
    int hz = atlas_tune_xover_hz(xover);

    if (n)
        what[0] = '\0';
    if (!output_select || strcmp(output_select, "Speakers") || !channel_cfg || !has_lfe(channel_cfg))
        return 0;
    if (!is_on(redirect) || is_on(full_front)) {
        snprintf(what, n, "%s", !is_on(redirect)
                 ? _("la redirección de graves está apagada")
                 : _("los frontales están como full-range"));
        return 1;
    }
    if (hz < TUNE_XOVER_MIN_HZ || hz > TUNE_XOVER_MAX_HZ) {
        snprintf(what, n, _("crossover de %d Hz (lo sensato para satélites pequeños: %d-%d Hz)"), hz,
                 TUNE_XOVER_MIN_HZ, TUNE_XOVER_MAX_HZ);
        return 1;
    }
    if (xbass_xover != xover) {
        snprintf(what, n, _("el crossover de X-Bass (%d Hz) no es el de la redirección (%d Hz): el driver "
                 "usa el de X-Bass al cambiar de salida o al reanudar"), atlas_tune_xover_hz(xbass_xover), hz);
        return 1;
    }
    return 0;
}

int atlas_tune_bass_stacked(const char *xbass_switch, const char *preset_json, char *what, size_t n)
{
    JsonParser *p;
    JsonObject *root, *out;
    JsonArray *order;
    int found = 0;
    guint i;

    if (n)
        what[0] = '\0';
    if (!xbass_switch || strncmp(xbass_switch, "on", 2) || !preset_json)
        return 0;
    p = json_parser_new();
    if (!json_parser_load_from_data(p, preset_json, -1, NULL) || !JSON_NODE_HOLDS_OBJECT(json_parser_get_root(p)))
        goto done;
    root = json_node_get_object(json_parser_get_root(p));
    if (!json_object_has_member(root, "output") ||
        !JSON_NODE_HOLDS_OBJECT(json_object_get_member(root, "output")))
        goto done;
    out = json_object_get_object_member(root, "output");
    if (!json_object_has_member(out, "plugins_order") ||
        !JSON_NODE_HOLDS_ARRAY(json_object_get_member(out, "plugins_order")))
        goto done;
    order = json_object_get_array_member(out, "plugins_order");
    for (i = 0; i < json_array_get_length(order) && !found; i++) {
        JsonNode *el = json_array_get_element(order, i);
        const char *key = JSON_NODE_HOLDS_VALUE(el) ? json_node_get_string(el) : NULL;
        const char *label = NULL;
        JsonObject *plug;
        if (!key)
            continue;
        if (!strncmp(key, "bass_loudness#", 14))
            label = "Bass Loudness";
        else if (!strncmp(key, "bass_enhancer#", 14))
            label = "Bass Enhancer";
        if (!label || !json_object_has_member(out, key) || !JSON_NODE_HOLDS_OBJECT(json_object_get_member(out, key)))
            continue;
        plug = json_object_get_object_member(out, key);
        if (json_object_has_member(plug, "bypass") && json_object_get_boolean_member(plug, "bypass"))
            continue;   /* está en la cadena pero apagado */
        snprintf(what, n, "%s", label);
        found = 1;
    }
done:
    g_object_unref(p);
    return found;
}

/* ===================================================== con E/S */

static int hp_file(char *buf, size_t n)
{
    return atlas_path_join(buf, n, atlas_config_dir(), TUNE_HP_FILE);
}

int atlas_tune_load(AtlasTuneCorrection *c)
{
    memset(c, 0, sizeof(*c));
    if (atlas_output_mode() == ATLAS_OUT_HEADPHONES) {
        char path[PATH_MAX], *txt;
        int n;
        c->crossfeed = atlas_conf_bool("tune.crossfeed");
        if (!*atlas_conf_get("tune.headphones") || hp_file(path, sizeof(path)) != 0)
            return atlas_tune_active(c);
        txt = atlas_read_file(path, TUNE_CURVE_MAX_BYTES);
        n = atlas_tune_graphic_parse(txt, c->hz, c->db, ATLAS_TUNE_MAX_POINTS);
        free(txt);
        c->npoints = n > 0 ? n : 0;
    } else {
        /* una configuración mal escrita a mano se ignora: mejor sin corrección que una a medias */
        if (atlas_tune_room_parse(atlas_conf_get("tune.room"), c) != 0)
            c->ncuts = 0;
        if (atlas_tune_balance_parse(atlas_conf_get("tune.balance"), &c->balance) != 0)
            c->balance = 0.0;
    }
    return atlas_tune_active(c);
}

int atlas_tune_configured(void)
{
    AtlasTuneCorrection c;
    char path[PATH_MAX];

    memset(&c, 0, sizeof(c));
    if (atlas_tune_room_parse(atlas_conf_get("tune.room"), &c) == 0 && c.ncuts > 0)
        return 1;
    if (atlas_tune_balance_parse(atlas_conf_get("tune.balance"), &c.balance) == 0 && fabs(c.balance) >= 0.05)
        return 1;
    if (atlas_conf_bool("tune.crossfeed"))
        return 1;
    return *atlas_conf_get("tune.headphones") && hp_file(path, sizeof(path)) == 0 && atlas_file_exists(path);
}

static const char *mode_text(void)
{
    return atlas_output_mode() == ATLAS_OUT_HEADPHONES ? _("auriculares") : _("altavoces");
}

/* Tras cambiar la corrección: presets regenerados y el actual recargado. */
static int after_change(const char *what, AtlasOutputMode only_mode)
{
    int on_now = atlas_output_mode() == only_mode;
    if (atlas_eq_correction_changed(1) < 0)
        return 1;
    printf("%s%s\n", what, on_now ? "" : only_mode == ATLAS_OUT_HEADPHONES
                                         ? _(" Se aplicará al pasar a auriculares.")
                                         : _(" Se aplicará al volver a los altavoces."));
    return 0;
}

int atlas_cmd_tune_crossfeed(int argc, char **argv)
{
    if (argc == 0) {
        printf(_("Crossfeed (auriculares): %s\n"), atlas_conf_bool("tune.crossfeed") ? _("sí") : _("no"));
        return 0;
    }
    if (strcmp(argv[0], "on") && strcmp(argv[0], "off")) {
        fprintf(stderr, _("Uso: audio-profile eq crossfeed [on|off]\n"));
        return 2;
    }
    atlas_conf_set("tune.crossfeed", !strcmp(argv[0], "on") ? "yes" : "no");
    return after_change(!strcmp(argv[0], "on")
                            ? _("Crossfeed activado: la música deja de sonar «dentro de la cabeza» con auriculares.")
                            : "Crossfeed apagado.",
                        ATLAS_OUT_HEADPHONES);
}

int atlas_cmd_tune_room(int argc, char **argv)
{
    AtlasTuneCorrection c;
    char text[256] = "", canon[256];
    size_t o = 0;
    int i;

    memset(&c, 0, sizeof(c));
    if (argc == 0) {
        atlas_tune_room_parse(atlas_conf_get("tune.room"), &c);
        atlas_tune_room_format(&c, canon, sizeof(canon));
        printf(_("Cortes de sala: %s\n"), canon[0] ? canon : _("ninguno"));
        return 0;
    }
    for (i = 0; i < argc; i++) {
        int w = snprintf(text + o, sizeof(text) - o, "%s%s", i ? " " : "", argv[i]);
        if (w < 0 || (size_t)w >= sizeof(text) - o) {
            fprintf(stderr, _("Demasiados puntos.\n"));
            return 2;
        }
        o += (size_t)w;
    }
    if (atlas_tune_room_parse(text, &c) != 0) {
        fprintf(stderr, _("Puntos no válidos: «%s».\nFormato: <Hz>:<dB> con Hz entre %.0f y %.0f y dB entre %.0f "
                        "y -0.5 (hasta %d). Ejemplo: audio-profile eq room 63:-4 100:-3\n"),
                text, ATLAS_TUNE_CUT_MIN_HZ, ATLAS_TUNE_CUT_MAX_HZ, ATLAS_TUNE_CUT_MIN_DB, ATLAS_TUNE_MAX_CUTS);
        return 2;
    }
    atlas_tune_room_format(&c, canon, sizeof(canon));
    if (atlas_conf_set("tune.room", canon) != 0)
        return 1;
    if (c.ncuts)
        printf(_("Cortes de sala: %s\n"), canon);
    return after_change(c.ncuts ? _("Corrección de sala guardada.") : _("Corrección de sala quitada."), ATLAS_OUT_SPEAKERS);
}

int atlas_cmd_tune_balance(int argc, char **argv)
{
    double v;
    char text[32];

    if (argc == 0) {
        atlas_tune_balance_parse(atlas_conf_get("tune.balance"), &v);
        printf(_("Balance: %+.1f (%s)\n"), v, v < 0 ? _("hacia la izquierda") : v > 0 ? _("hacia la derecha") : "centrado");
        return 0;
    }
    if (atlas_tune_balance_parse(argv[0], &v) != 0) {
        fprintf(stderr, _("Balance no válido: «%s» (de -%.0f a %.0f; 0 = centro).\n"), argv[0],
                ATLAS_TUNE_BALANCE_MAX, ATLAS_TUNE_BALANCE_MAX);
        return 2;
    }
    snprintf(text, sizeof(text), "%g", v);
    if (atlas_conf_set("tune.balance", fabs(v) < 0.05 ? "" : text) != 0)
        return 1;
    printf(_("Balance: %+.1f\n"), v);
    return after_change("Balance guardado.", ATLAS_OUT_SPEAKERS);
}

/* ---------------------------------------------------- auriculares */

/* El índice de AutoEq, descargado como mucho una vez por semana. */
static char *index_text(int verbose)
{
    char path[PATH_MAX], tmp[PATH_MAX];
    struct stat st;
    int fresh;

    if (atlas_path_join(path, sizeof(path), atlas_state_dir(), TUNE_INDEX_FILE) != 0 ||
        snprintf(tmp, sizeof(tmp), "%s.part", path) >= (int)sizeof(tmp))
        return NULL;
    fresh = stat(path, &st) == 0 && time(NULL) - st.st_mtime < TUNE_INDEX_MAX_AGE_S && st.st_size > 0;
    if (!fresh) {
        atlas_mkdirs(atlas_state_dir());
        if (verbose)
            fprintf(stderr, _("Descargando el índice de AutoEq...\n"));
        if (atlas_runl(NULL, TUNE_NET_TIMEOUT_MS, "curl", "-fsSL", "-m", "30", "-A", TUNE_UA, "-o", tmp,
                       TUNE_INDEX_URL, NULL) == 0 && rename(tmp, path) == 0) {
            fresh = 1;
        } else {
            unlink(tmp);
            if (verbose)
                fprintf(stderr, _("No pude descargar el índice de AutoEq%s.\n"),
                        atlas_file_exists(path) ? _(" (uso el que tenía)") : "");
        }
    }
    return atlas_read_file(path, TUNE_INDEX_MAX_BYTES);
}

typedef struct {
    char name[128];
    char sources[160];
    int score;
} SearchHit;

/* Añade o mejora un modelo en la lista (ordenada por puntuación). */
static int add_hit(SearchHit *hits, int n, const AtlasTuneEntry *e, int score)
{
    int i, pos;

    for (i = 0; i < n; i++)
        if (!strcmp(hits[i].name, e->name)) {
            size_t l = strlen(hits[i].sources);
            if (!strstr(hits[i].sources, e->source) && l + strlen(e->source) + 3 < sizeof(hits[i].sources))
                snprintf(hits[i].sources + l, sizeof(hits[i].sources) - l, ", %s", e->source);
            return n;
        }
    for (pos = 0; pos < n && hits[pos].score >= score; pos++)
        ;
    if (pos >= TUNE_SEARCH_MAX)
        return n;
    if (n == TUNE_SEARCH_MAX)
        n--;
    memmove(&hits[pos + 1], &hits[pos], (size_t)(n - pos) * sizeof(*hits));
    snprintf(hits[pos].name, sizeof(hits[pos].name), "%s", e->name);
    snprintf(hits[pos].sources, sizeof(hits[pos].sources), "%s", e->source);
    hits[pos].score = score;
    return n + 1;
}

static int search(const char *index, const char *query, SearchHit *hits)
{
    char *copy = strdup(index), *line, *save = NULL;
    char last[128] = "";
    int n = 0, last_score = 0;

    if (!copy)
        return 0;
    for (line = strtok_r(copy, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        AtlasTuneEntry e;
        if (atlas_tune_index_line(line, &e) != 0)
            continue;
        /* el índice va por orden alfabético: un modelo repetido (otra fuente) no se puntúa dos veces */
        if (strcmp(e.name, last)) {
            snprintf(last, sizeof(last), "%s", e.name);
            last_score = atlas_tune_name_score(query, e.name);
        }
        if (last_score > 0)
            n = add_hit(hits, n, &e, last_score);
    }
    free(copy);
    return n;
}

static int cmd_hp_search(const char *query)
{
    SearchHit hits[TUNE_SEARCH_MAX];
    char *index = index_text(!atlas_json_mode);
    int n, i;

    if (!index) {
        fprintf(stderr, _("Sin índice de AutoEq (¿hay internet y curl?).\n"));
        return 1;
    }
    n = search(index, query, hits);
    free(index);
    if (atlas_json_mode) {
        JsonBuilder *b = json_builder_new();
        json_builder_begin_object(b);
        atlas_json_kv_str(b, "query", query);
        json_builder_set_member_name(b, "results");
        json_builder_begin_array(b);
        for (i = 0; i < n; i++) {
            json_builder_begin_object(b);
            atlas_json_kv_str(b, "name", hits[i].name);
            atlas_json_kv_str(b, "sources", hits[i].sources);
            json_builder_end_object(b);
        }
        json_builder_end_array(b);
        json_builder_end_object(b);
        atlas_json_print(b);
        return 0;
    }
    if (!n) {
        printf(_("No encuentro auriculares parecidos a «%s» en AutoEq.\n"), query);
        return 1;
    }
    for (i = 0; i < n; i++)
        printf("  %-44s %s\n", hits[i].name, hits[i].sources);
    printf(_("Para usar uno: audio-profile eq headphones set \"<modelo>\"\n"));
    return 0;
}

static int by_rank(const void *a, const void *b)
{
    const AtlasTuneEntry *x = a, *y = b;
    return atlas_tune_source_rank(x->source) - atlas_tune_source_rank(y->source);
}

/* Descarga la curva de una medición. n puntos o -1. */
static int fetch_curve(const AtlasTuneEntry *e, double *hz, double *db)
{
    char url[640], *out = NULL;
    const char *leaf = strrchr(e->path, '/');
    int n = -1;

    leaf = leaf ? leaf + 1 : e->path;
    if (snprintf(url, sizeof(url), "%s%s/%s%%20GraphicEQ.txt", TUNE_RESULTS_URL, e->path, leaf) >= (int)sizeof(url))
        return -1;
    if (atlas_runl(&out, TUNE_NET_TIMEOUT_MS, "curl", "-fsSL", "-m", "20", "-A", TUNE_UA, url, NULL) == 0)
        n = atlas_tune_graphic_parse(out, hz, db, ATLAS_TUNE_MAX_POINTS);
    free(out);
    return n;
}

/* Guarda la curva como la de tus auriculares y la aplica. */
static int hp_save(const char *model, const char *text)
{
    char path[PATH_MAX];

    if (hp_file(path, sizeof(path)) != 0)
        return 1;
    atlas_mkdirs(atlas_config_dir());
    if (atlas_write_file_atomic(path, text) != 0 || atlas_conf_set("tune.headphones", model) != 0) {
        fprintf(stderr, _("No pude guardar la corrección en %s\n"), path);
        return 1;
    }
    return after_change(_("Corrección de auriculares guardada."), ATLAS_OUT_HEADPHONES);
}

/* Correcciones que vienen con Atlas. Con model, devuelve el texto de esa
 * (free) o NULL; sin model, las muestra (JSON o texto). */
static char *shipped(const char *model)
{
    char dir[PATH_MAX], name[128], about[256], *found = NULL;
    JsonBuilder *b = !model && atlas_json_mode ? json_builder_new() : NULL;
    struct dirent **list = NULL;
    int i, n;

    snprintf(dir, sizeof(dir), "%s/%s", atlas_data_dir(), TUNE_SHIPPED_DIR);
    n = scandir(dir, &list, NULL, alphasort);
    if (b)
        json_builder_begin_array(b);
    for (i = 0; i < n; i++) {
        char path[PATH_MAX], *txt = NULL;
        const char *ext = strrchr(list[i]->d_name, '.');
        if (!found && ext && !strcmp(ext, ".txt") && atlas_path_join(path, sizeof(path), dir, list[i]->d_name) == 0)
            txt = atlas_read_file(path, TUNE_CURVE_MAX_BYTES);
        if (txt && atlas_tune_header(txt, "modelo", name, sizeof(name)) == 0) {
            atlas_tune_header(txt, "fuentes", about, sizeof(about));
            if (model && !strcasecmp(model, name)) {
                found = txt;
                txt = NULL;
            } else if (b) {
                json_builder_begin_object(b);
                atlas_json_kv_str(b, "name", name);
                atlas_json_kv_str(b, "sources", about);
                json_builder_end_object(b);
            } else if (!model) {
                printf("  %-28s %s\n", name, about);
            }
        }
        free(txt);
        free(list[i]);
    }
    free(list);
    if (b) {
        json_builder_end_array(b);
        atlas_json_print(b);
    }
    return found;
}

static int set_shipped(const char *model)
{
    char name[128], *text = shipped(model);
    int rc;

    if (!text)
        return -1;
    atlas_tune_header(text, "modelo", name, sizeof(name));
    printf(_("Auriculares: %s (incluida con Atlas)\n"), name);
    rc = hp_save(name, text);
    free(text);
    return rc;
}

static int cmd_hp_set(const char *model)
{
    AtlasTuneEntry found[32];
    double *buf = NULL;
    char *index, *copy = NULL, *line, *save = NULL;
    char sources[160] = "", *text = NULL;
    int nfound = 0, k = 0, i, rc = set_shipped(model);

    if (rc >= 0)
        return rc;
    rc = 1;
    if (!(index = index_text(1))) {
        fprintf(stderr, _("Sin índice de AutoEq (¿hay internet y curl?).\n"));
        return 1;
    }
    if (!(copy = strdup(index)))
        goto out;
    for (line = strtok_r(copy, "\n", &save); line && nfound < 32; line = strtok_r(NULL, "\n", &save)) {
        AtlasTuneEntry e;
        if (atlas_tune_index_line(line, &e) == 0 && !strcasecmp(e.name, model))
            found[nfound++] = e;
    }
    if (!nfound) {
        SearchHit hits[TUNE_SEARCH_MAX];
        int n = search(index, model, hits);
        fprintf(stderr, _("No encuentro «%s» en AutoEq.\n"), model);
        for (i = 0; i < n && i < 5; i++)
            fprintf(stderr, "%s  %s\n", i ? "" : _("¿Quizá?\n"), hits[i].name);
        goto out;
    }
    qsort(found, (size_t)nfound, sizeof(found[0]), by_rank);
    buf = calloc((size_t)ATLAS_TUNE_SOURCES_MAX * 2 * ATLAS_TUNE_MAX_POINTS, sizeof(double));
    if (!buf)
        goto out;
    {
        const double *hzs[ATLAS_TUNE_SOURCES_MAX], *dbs[ATLAS_TUNE_SOURCES_MAX];
        int ns[ATLAS_TUNE_SOURCES_MAX];
        double avg[ATLAS_TUNE_MAX_POINTS];
        size_t tl = 64 * 1024;
        for (i = 0; i < nfound && k < ATLAS_TUNE_SOURCES_MAX; i++) {
            double *hz = buf + (size_t)k * 2 * ATLAS_TUNE_MAX_POINTS, *db = hz + ATLAS_TUNE_MAX_POINTS;
            int n = fetch_curve(&found[i], hz, db);
            size_t l = strlen(sources);
            if (n < 2) {
                fprintf(stderr, _("  sin datos de %s\n"), found[i].source);
                continue;
            }
            hzs[k] = hz;
            dbs[k] = db;
            ns[k] = n;
            k++;
            snprintf(sources + l, sizeof(sources) - l, "%s%s", l ? ", " : "", found[i].source);
        }
        if (!k) {
            fprintf(stderr, _("No pude descargar ninguna medición de «%s».\n"), found[0].name);
            goto out;
        }
        atlas_tune_average(hzs, dbs, ns, k, avg);
        atlas_tune_normalize(hzs[0], avg, ns[0]);
        if (!(text = malloc(tl)))
            goto out;
        {
            int w = snprintf(text, tl, "# Atlas · corrección de auriculares (AutoEq, hacia la curva Harman)\n"
                                       "# modelo: %s\n# fuentes: %s\n", found[0].name, sources);
            if (w < 0 || (size_t)w >= tl || atlas_tune_graphic_format(hzs[0], avg, ns[0], text + w, tl - (size_t)w) != 0)
                goto out;
        }
    }
    printf(_("Auriculares: %s (%s: %s)\n"), found[0].name, k == 1 ? _("una medición") : _("promedio de varias mediciones"),
           sources);
    rc = hp_save(found[0].name, text);
out:
    free(text);
    free(buf);
    free(copy);
    free(index);
    return rc;
}

static int cmd_hp_off(void)
{
    char path[PATH_MAX];

    if (hp_file(path, sizeof(path)) == 0)
        unlink(path);
    if (atlas_conf_set("tune.headphones", "") != 0)
        return 1;
    return after_change(_("Corrección de auriculares quitada."), ATLAS_OUT_HEADPHONES);
}

int atlas_cmd_tune_headphones(int argc, char **argv)
{
    char text[160] = "";
    size_t o = 0;
    int i;

    if (argc == 0) {
        const char *m = atlas_conf_get("tune.headphones");
        printf(_("Corrección de auriculares: %s\n"), *m ? m : _("ninguna"));
        return 0;
    }
    for (i = 1; i < argc; i++) {
        int w = snprintf(text + o, sizeof(text) - o, "%s%s", i > 1 ? " " : "", argv[i]);
        if (w < 0 || (size_t)w >= sizeof(text) - o) {
            fprintf(stderr, _("Nombre demasiado largo.\n"));
            return 2;
        }
        o += (size_t)w;
    }
    if (!strcmp(argv[0], "search") && text[0])
        return cmd_hp_search(text);
    if (!strcmp(argv[0], "set") && text[0])
        return cmd_hp_set(text);
    if (!strcmp(argv[0], "off"))
        return cmd_hp_off();
    if (!strcmp(argv[0], "presets")) {
        shipped(NULL);
        return 0;
    }
    fprintf(stderr, _("Uso: audio-profile eq headphones [presets | search <texto> | set <modelo> | off]\n"));
    return 2;
}

void atlas_tune_status(JsonBuilder *b)
{
    AtlasTuneCorrection c, room;
    char cuts[256];
    double bal = 0.0;
    int active = atlas_tune_load(&c);
    const char *hp = atlas_conf_get("tune.headphones");

    memset(&room, 0, sizeof(room));
    atlas_tune_room_parse(atlas_conf_get("tune.room"), &room);
    atlas_tune_room_format(&room, cuts, sizeof(cuts));
    atlas_tune_balance_parse(atlas_conf_get("tune.balance"), &bal);
    if (b) {
        json_builder_set_member_name(b, "tune");
        json_builder_begin_object(b);
        atlas_json_kv_str(b, "mode", atlas_output_mode_name(atlas_output_mode()));
        atlas_json_kv_str(b, "room", cuts);
        atlas_json_kv_double(b, "balance", bal);
        atlas_json_kv_str(b, "headphones", hp);
        atlas_json_kv_bool(b, "crossfeed", atlas_conf_bool("tune.crossfeed"));
        atlas_json_kv_bool(b, "active", active);
        json_builder_end_object(b);
        return;
    }
    printf(_("Corrección             : %s (salida: %s)\n"), active ? _("activa") : _("ninguna"), mode_text());
    printf(_("  Sala (altavoces)     : %s\n"), cuts[0] ? cuts : _("sin cortes"));
    printf(_("  Balance (altavoces)  : %+.1f\n"), bal);
    printf(_("  Auriculares          : %s\n"), *hp ? hp : _("sin corrección"));
}
