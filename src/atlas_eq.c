#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#include "atlas.h"
#include "atlas_eq.h"
#include "atlas_mpd.h"
#include "atlas_nowplaying.h"
#include "profile.h"

#define EQ_SAMPLE_RATE      48000.0   /* EasyEffects trabaja a 48 kHz */
#define EQ_LEVEL_POINTS     240       /* muestras log entre 20 Hz y 20 kHz */
#define EQ_OUTPUT_LIMIT_DB  24.0
#define EQ_FAMILIES_MAX_BYTES (64 * 1024)
#define EQ_PRESET_MAX_BYTES (4 * 1024 * 1024)
#define EQ_FACTORY_BASE     "Atlas_Base"   /* presets/easyeffects/, si no hay el tuyo */
#define EQ_ONLINE_WAIT_MS   (2 * 60 * 1000)   /* tras esto se deja de mirar la caché de internet */

/* ============================================================ familias */

static int parse_point(const char *tok, double *hz, double *db)
{
    char *end;
    const char *colon = strchr(tok, ':');

    if (!colon)
        return -1;
    errno = 0;
    *hz = strtod(tok, &end);
    if (end != colon || errno || !isfinite(*hz) || *hz <= 0.0 || *hz > 30000.0)
        return -1;
    *db = strtod(colon + 1, &end);
    if (*end || end == colon + 1 || errno || !isfinite(*db) || fabs(*db) > 24.0)
        return -1;
    return 0;
}

/* Una línea "familia preset modo [Hz:dB...]". 0 si es válida. */
static int parse_family_line(char *line, AtlasEqFamily *f)
{
    char *save = NULL, *tok;

    memset(f, 0, sizeof(*f));
    tok = strtok_r(line, " \t\r", &save);
    if (!tok || strlen(tok) >= sizeof(f->family) || !atlas_safe_name(tok))
        return -1;
    snprintf(f->family, sizeof(f->family), "%s", tok);
    tok = strtok_r(NULL, " \t\r", &save);
    if (!tok || strlen(tok) >= sizeof(f->preset) || !atlas_safe_name(tok))
        return -1;
    snprintf(f->preset, sizeof(f->preset), "%s", tok);
    tok = strtok_r(NULL, " \t\r", &save);
    if (!tok)
        return -1;
    if (!strcmp(tok, "flat"))
        f->flat = 1;
    else if (strcmp(tok, "relative"))
        return -1;
    while ((tok = strtok_r(NULL, " \t\r", &save))) {
        double hz, db;
        if (f->npoints >= ATLAS_EQ_MAX_POINTS || parse_point(tok, &hz, &db) != 0)
            return -1;
        if (f->npoints && hz <= f->hz[f->npoints - 1])
            return -1;   /* las frecuencias deben ir en orden */
        f->hz[f->npoints] = hz;
        f->db[f->npoints] = db;
        f->npoints++;
    }
    return f->flat || f->npoints > 0 ? 0 : -1;
}

int atlas_eq_families_parse(const char *text, AtlasEqFamily *out, int max, int have)
{
    char *copy, *line, *save = NULL;

    if (!text || have >= max)
        return have;
    copy = strdup(text);
    if (!copy)
        return have;
    for (line = strtok_r(copy, "\n", &save); line && have < max; line = strtok_r(NULL, "\n", &save)) {
        AtlasEqFamily f;
        char *hash = strchr(line, '#');
        int i, dup = 0;
        if (hash)
            *hash = '\0';
        if (parse_family_line(line, &f) != 0)
            continue;
        for (i = 0; i < have; i++)
            if (!strcmp(out[i].family, f.family))
                dup = 1;
        if (!dup)
            out[have++] = f;
    }
    free(copy);
    return have;
}

int atlas_eq_families_load(AtlasEqFamily *out, int max)
{
    char path[PATH_MAX], *txt;
    int n = 0;

    snprintf(path, sizeof(path), "%s/eq-families.conf", atlas_config_dir());
    txt = atlas_read_file(path, EQ_FAMILIES_MAX_BYTES);
    n = atlas_eq_families_parse(txt, out, max, n);
    free(txt);
    snprintf(path, sizeof(path), "%s/presets/eq/families.conf", atlas_data_dir());
    txt = atlas_read_file(path, EQ_FAMILIES_MAX_BYTES);
    n = atlas_eq_families_parse(txt, out, max, n);
    free(txt);
    return n;
}

const char *atlas_eq_preset_for(const AtlasEqFamily *f, int n, const char *family, const char *base)
{
    int i;
    if (family && *family)
        for (i = 0; i < n; i++)
            if (!strcmp(f[i].family, family))
                return f[i].preset;
    return base;
}

double atlas_eq_curve_at(const AtlasEqFamily *f, double hz)
{
    int i;

    if (!f || f->flat || f->npoints == 0)
        return 0.0;
    if (hz <= f->hz[0])
        return f->db[0];
    if (hz >= f->hz[f->npoints - 1])
        return f->db[f->npoints - 1];
    for (i = 1; i < f->npoints; i++)
        if (hz <= f->hz[i]) {
            double t = log(hz / f->hz[i - 1]) / log(f->hz[i] / f->hz[i - 1]);
            return f->db[i - 1] + t * (f->db[i] - f->db[i - 1]);
        }
    return f->db[f->npoints - 1];
}

/* ==================================================== nivel percibido */

/* |H|² en dB de un filtro de campana RBJ (Audio EQ Cookbook) en f. */
static double peaking_db(double f0, double gain_db, double q, double f)
{
    double A = pow(10.0, gain_db / 40.0);
    double w0 = 2.0 * M_PI * f0 / EQ_SAMPLE_RATE, w = 2.0 * M_PI * f / EQ_SAMPLE_RATE;
    double alpha = sin(w0) / (2.0 * q), c0 = cos(w0);
    double b0 = 1.0 + alpha * A, b1 = -2.0 * c0, b2 = 1.0 - alpha * A;
    double a0 = 1.0 + alpha / A, a1 = -2.0 * c0, a2 = 1.0 - alpha / A;
    /* H(e^jw) = (b0 + b1 e^-jw + b2 e^-2jw) / (a0 + a1 e^-jw + a2 e^-2jw) */
    double nr = b0 + b1 * cos(w) + b2 * cos(2 * w), ni = -(b1 * sin(w) + b2 * sin(2 * w));
    double dr = a0 + a1 * cos(w) + a2 * cos(2 * w), di = -(a1 * sin(w) + a2 * sin(2 * w));
    return 10.0 * log10((nr * nr + ni * ni) / (dr * dr + di * di));
}

/* Ponderación A (IEC 61672) en potencia lineal. */
static double a_weight(double f)
{
    double f2 = f * f;
    double ra = (12194.0 * 12194.0 * f2 * f2) /
                ((f2 + 20.6 * 20.6) * sqrt((f2 + 107.7 * 107.7) * (f2 + 737.9 * 737.9)) * (f2 + 12194.0 * 12194.0));
    return pow(10.0, (20.0 * log10(ra) + 2.0) / 10.0);
}

double atlas_eq_level_db(const double *hz, const double *gain, const double *q, int n)
{
    double sum = 0.0, wsum = 0.0;
    int i, k;

    if (n <= 0)
        return 0.0;
    /* puntos a igual distancia en escala logarítmica = ruido rosa (misma
     * energía por octava); cada uno pesa según lo que oye el oído */
    for (i = 0; i < EQ_LEVEL_POINTS; i++) {
        double f = 20.0 * pow(1000.0, (double)i / (EQ_LEVEL_POINTS - 1));
        double db = 0.0, w = a_weight(f);
        for (k = 0; k < n; k++)
            if (hz[k] > 0.0 && hz[k] < EQ_SAMPLE_RATE / 2.0 && q[k] > 0.0 && gain[k] != 0.0)
                db += peaking_db(hz[k], gain[k], q[k], f);
        sum += w * pow(10.0, db / 10.0);
        wsum += w;
    }
    return 10.0 * log10(sum / wsum);
}

/* ===================================================== generar preset */

static double clamp(double v, double lo, double hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

static double round_to(double v, double step)
{
    return round(v / step) * step;
}

static double member_double(JsonObject *o, const char *k, double def)
{
    JsonNode *n = o && json_object_has_member(o, k) ? json_object_get_member(o, k) : NULL;
    return n && JSON_NODE_HOLDS_VALUE(n) ? json_node_get_double(n) : def;
}

/* Clave del ecualizador en plugins_order ("equalizer#0"), o NULL. */
static const char *find_equalizer(JsonObject *pipeline)
{
    JsonArray *order;
    guint i;

    if (!json_object_has_member(pipeline, "plugins_order"))
        return NULL;
    order = json_object_get_array_member(pipeline, "plugins_order");
    for (i = 0; order && i < json_array_get_length(order); i++) {
        const char *s = json_array_get_string_element(order, i);
        if (s && !strncmp(s, "equalizer#", 10) && json_object_has_member(pipeline, s))
            return s;
    }
    return NULL;
}

/* Aplica la familia a un canal; guarda frecuencias y ganancias (antes y
 * después) para medir el nivel. -1 si falta alguna banda. */
static int apply_channel(JsonObject *ch, int bands, const AtlasEqFamily *f,
                         double *hz, double *g_old, double *g_new, double *q)
{
    int i;
    for (i = 0; i < bands; i++) {
        char key[16];
        JsonObject *b;
        snprintf(key, sizeof(key), "band%d", i);
        if (!json_object_has_member(ch, key))
            return -1;
        b = json_object_get_object_member(ch, key);
        if (!b || !json_object_has_member(b, "frequency"))
            return -1;
        hz[i] = member_double(b, "frequency", 0.0);
        q[i] = member_double(b, "q", 1.0);
        g_old[i] = member_double(b, "gain", 0.0);
        g_new[i] = f->flat ? 0.0
                           : round_to(clamp(g_old[i] + atlas_eq_curve_at(f, hz[i]),
                                            -ATLAS_EQ_BAND_LIMIT_DB, ATLAS_EQ_BAND_LIMIT_DB), 0.01);
        json_object_set_double_member(b, "gain", g_new[i]);
    }
    return 0;
}

int atlas_eq_build_preset(const char *base_json, const AtlasEqFamily *f, char **out, double *comp_db)
{
    JsonParser *p = NULL;
    JsonGenerator *g = NULL;
    JsonObject *root, *pipeline, *eq, *left, *right;
    const char *eqkey;
    double *buf = NULL;
    int bands, r = -1;

    *out = NULL;
    if (comp_db)
        *comp_db = 0.0;
    if (!base_json || !f)
        return -1;
    p = json_parser_new();
    if (!json_parser_load_from_data(p, base_json, -1, NULL) || !JSON_NODE_HOLDS_OBJECT(json_parser_get_root(p)))
        goto out;
    root = json_node_get_object(json_parser_get_root(p));
    if (!json_object_has_member(root, "output"))
        goto out;
    pipeline = json_object_get_object_member(root, "output");
    if (!pipeline || !(eqkey = find_equalizer(pipeline)))
        goto out;
    eq = json_object_get_object_member(pipeline, eqkey);
    bands = eq ? (int)member_double(eq, "num-bands", 0) : 0;
    if (bands <= 0 || bands > 64 || !json_object_has_member(eq, "left") || !json_object_has_member(eq, "right"))
        goto out;
    left = json_object_get_object_member(eq, "left");
    right = json_object_get_object_member(eq, "right");
    buf = calloc((size_t)bands * 8, sizeof(double));
    if (!buf || !left || !right)
        goto out;
    {
        double *hz = buf, *g_old = buf + bands, *g_new = buf + 2 * bands, *q = buf + 3 * bands;
        double *rhz = buf + 4 * bands, *rold = buf + 5 * bands, *rnew = buf + 6 * bands, *rq = buf + 7 * bands;
        double comp, out_gain;
        if (apply_channel(left, bands, f, hz, g_old, g_new, q) != 0 ||
            apply_channel(right, bands, f, rhz, rold, rnew, rq) != 0)
            goto out;
        /* mismo volumen percibido que la base: lo que sube el ecualizador
         * se resta en su ganancia de salida */
        comp = round_to(atlas_eq_level_db(hz, g_old, q, bands) - atlas_eq_level_db(hz, g_new, q, bands), 0.1);
        out_gain = clamp(member_double(eq, "output-gain", 0.0) + comp, -EQ_OUTPUT_LIMIT_DB, EQ_OUTPUT_LIMIT_DB);
        json_object_set_double_member(eq, "output-gain", round_to(out_gain, 0.1));
        if (comp_db)
            *comp_db = comp;
    }
    g = json_generator_new();
    json_generator_set_root(g, json_parser_get_root(p));
    json_generator_set_pretty(g, TRUE);
    json_generator_set_indent(g, 4);
    {
        gchar *txt = json_generator_to_data(g, NULL);
        if (txt) {
            *out = strdup(txt);
            g_free(txt);
            r = *out ? 0 : -1;
        }
    }
out:
    free(buf);
    if (g)
        g_object_unref(g);
    if (p)
        g_object_unref(p);
    return r;
}

/* ====================================================== qué mirar */

static int stream_is_mpd(const AtlasAutoStream *st)
{
    return !strcmp(st->binary, "mpd") || !strcmp(st->app, "Music Player Daemon") ||
           !strncmp(st->media, "mpd.", 4);
}

int atlas_eq_source_kind(const char *profile, const AtlasAutoStream *st)
{
    if (!profile || !st)
        return ATLAS_EQ_SRC_NONE;
    if (!strcmp(profile, "music") && stream_is_mpd(st))
        return ATLAS_EQ_SRC_MPD;
    if (!strcmp(profile, "retro"))
        return ATLAS_EQ_SRC_RETRO;
    return ATLAS_EQ_SRC_NONE;
}

/* ================================================ archivos de EasyEffects */

static int presets_dir(char *buf, size_t n)
{
    const char *x = getenv("ATLAS_EE_PRESETS_DIR"), *d = getenv("XDG_DATA_HOME"), *h = getenv("HOME");
    if (x && *x)
        return snprintf(buf, n, "%s", x) < (int)n ? 0 : -1;
    if (d && *d)
        return snprintf(buf, n, "%s/easyeffects/output", d) < (int)n ? 0 : -1;
    return snprintf(buf, n, "%s/.local/share/easyeffects/output", h ? h : "") < (int)n ? 0 : -1;
}

static int preset_path(const char *name, char *buf, size_t n)
{
    char dir[PATH_MAX];
    if (!atlas_safe_name(name) || presets_dir(dir, sizeof(dir)) != 0)
        return -1;
    return snprintf(buf, n, "%s/%s.json", dir, name) < (int)n ? 0 : -1;
}

static long long mtime_ns(const char *path)
{
    struct stat st;
    if (stat(path, &st) != 0)
        return -1;
    return (long long)st.st_mtim.tv_sec * 1000000000LL + st.st_mtim.tv_nsec;
}

/* Copia presets/easyeffects/Atlas_Base.json a EasyEffects (si no está). */
static int install_factory_base(int verbose)
{
    char src[PATH_MAX], dst[PATH_MAX], dir[PATH_MAX], *txt;
    int r;

    if (preset_path(EQ_FACTORY_BASE, dst, sizeof(dst)) != 0)
        return -1;
    if (atlas_file_exists(dst))
        return 0;
    snprintf(src, sizeof(src), "%s/presets/easyeffects/%s.json", atlas_data_dir(), EQ_FACTORY_BASE);
    if (!(txt = atlas_read_file(src, EQ_PRESET_MAX_BYTES))) {
        if (verbose)
            fprintf(stderr, "Falta el preset de fábrica %s (¿make install?).\n", src);
        return -1;
    }
    if (presets_dir(dir, sizeof(dir)) == 0)
        atlas_mkdirs(dir);
    r = atlas_write_file_atomic(dst, txt);
    free(txt);
    return r;
}

int atlas_eq_install(int force, int verbose)
{
    AtlasEqFamily fams[ATLAS_EQ_MAX_FAMILIES];
    char base_path[PATH_MAX], *base;
    const char *base_name = atlas_conf_get("eq.base_preset");
    long long base_mt;
    int n, i, written = 0;

    if (preset_path(base_name, base_path, sizeof(base_path)) != 0 ||
        !(base = atlas_read_file(base_path, EQ_PRESET_MAX_BYTES))) {
        /* sin tu preset base: se usa el de fábrica (ecualizador plano de
         * 32 bandas), que se copia a EasyEffects si aún no está */
        if (strcmp(base_name, EQ_FACTORY_BASE) != 0 && install_factory_base(verbose) == 0) {
            if (verbose)
                printf("No encuentro tu preset base «%s»: uso el de fábrica «%s».\n"
                       "(Para usar el tuyo: audio-profile eq base <preset>)\n", base_name, EQ_FACTORY_BASE);
            atlas_conf_set("eq.base_preset", EQ_FACTORY_BASE);
            return atlas_eq_install(force, verbose);
        }
        if (verbose)
            fprintf(stderr, "No encuentro el preset base de EasyEffects «%s» (%s).\n"
                            "Elige otro con: audio-profile eq base <preset>\n", base_name, base_path);
        return -1;
    }
    base_mt = mtime_ns(base_path);
    n = atlas_eq_families_load(fams, ATLAS_EQ_MAX_FAMILIES);
    for (i = 0; i < n; i++) {
        char path[PATH_MAX], *json = NULL, *cur;
        double comp = 0.0;
        long long mt;
        if (!strcmp(fams[i].preset, base_name) || preset_path(fams[i].preset, path, sizeof(path)) != 0)
            continue;   /* nunca se pisa la base */
        mt = mtime_ns(path);
        if (!force && mt >= 0 && mt >= base_mt)
            continue;   /* al día (o retocado por ti en EasyEffects) */
        if (atlas_eq_build_preset(base, &fams[i], &json, &comp) != 0) {
            if (verbose)
                fprintf(stderr, "Tu preset base «%s» no tiene ecualizador: no puedo generar %s.\n",
                        base_name, fams[i].preset);
            free(base);
            return -1;
        }
        cur = atlas_read_file(path, EQ_PRESET_MAX_BYTES);
        if (!cur || strcmp(cur, json)) {
            char dir[PATH_MAX];
            if (presets_dir(dir, sizeof(dir)) == 0)
                atlas_mkdirs(dir);
            if (atlas_write_file_atomic(path, json) == 0) {
                written++;
                if (verbose)
                    printf("  %-12s → %s (volumen compensado %+.1f dB)\n", fams[i].family, fams[i].preset, comp);
            }
        } else {
            /* mismo contenido: solo se renueva la fecha para no rehacerlo */
            utimensat(AT_FDCWD, path, NULL, 0);
        }
        free(cur);
        free(json);
    }
    free(base);
    return written;
}

/* ============================================= hablar con EasyEffects */

static int ee_socket_path(char *buf, size_t n)
{
    const char *x = getenv("ATLAS_EE_SOCKET"), *run = getenv("XDG_RUNTIME_DIR");
    if (x && *x)
        return snprintf(buf, n, "%s", x) < (int)n ? 0 : -1;
    if (!run || !*run)
        return -1;
    return snprintf(buf, n, "%s/EasyEffectsServer", run) < (int)n ? 0 : -1;
}

/* Pide a EasyEffects que cargue el preset de salida. 0 si se envió. */
static int ee_load_preset(const char *name)
{
    struct sockaddr_un sa = { .sun_family = AF_UNIX };
    char path[sizeof(sa.sun_path)], cmd[128];
    int fd, len, r = -1;

    if (!atlas_safe_name(name) || ee_socket_path(path, sizeof(path)) != 0)
        return -1;
    len = snprintf(cmd, sizeof(cmd), "load_preset:output:%s\n", name);
    if (len < 0 || (size_t)len >= sizeof(cmd))
        return -1;
    memcpy(sa.sun_path, path, strlen(path) + 1);
    /* socket local de EasyEffects: conecta o falla al instante */
    fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0)
        return -1;
    if (connect(fd, (struct sockaddr *)&sa, sizeof(sa)) == 0 &&
        send(fd, cmd, (size_t)len, MSG_NOSIGNAL) == len)
        r = 0;
    close(fd);
    return r;
}

/* ===================================================== requisito */

int atlas_eq_easyeffects_state(void)
{
    char path[PATH_MAX];
    struct stat st;

    if (ee_socket_path(path, sizeof(path)) == 0 && stat(path, &st) == 0 && S_ISSOCK(st.st_mode))
        return ATLAS_EE_RUNNING;
    return atlas_have_cmd("easyeffects") ? ATLAS_EE_CLOSED : ATLAS_EE_MISSING;
}

const char *atlas_eq_easyeffects_text(int state)
{
    switch (state) {
    case ATLAS_EE_RUNNING:
        return "abierto";
    case ATLAS_EE_CLOSED:
        return "instalado pero cerrado (ábrelo o: easyeffects --service-mode -w)";
    default:
        return "NO instalado: es necesario (paquete easyeffects)";
    }
}

/* ==================================================== estado del daemon */

static struct {
    char family[24];
    char preset[64];          /* último enviado con éxito ("" = ninguno) */
    char why[320];
    int kind;                 /* ATLAS_EQ_SRC_* del ganador */
    char profile[64];
    AtlasAutoStream winner;
    int have_winner;
    int mpd_dirty;            /* hay que volver a preguntar a MPD */
    long long pending_since;  /* esperando a internet desde... (0 = no) */
    char logged_error[96];    /* para no repetir el mismo aviso */
    char base[64];            /* preset base con el que se decidió */
    int retry;                /* EasyEffects no contestó: reintentar */
    int neutral;              /* lo último lo decidió apply_neutral (no una familia) */
} eqs;

static void state_path(char *buf, size_t n)
{
    snprintf(buf, n, "%s/eq.json", atlas_state_dir());
}

static void state_save(const char *source)
{
    char path[PATH_MAX], ts[64];
    JsonBuilder *b = json_builder_new();
    JsonGenerator *g = json_generator_new();
    JsonNode *root;
    gchar *txt;

    atlas_timestamp(ts, sizeof(ts), 0);
    json_builder_begin_object(b);
    atlas_json_kv_str(b, "family", eqs.family);
    atlas_json_kv_str(b, "preset", eqs.preset);
    atlas_json_kv_str(b, "why", eqs.why);
    atlas_json_kv_str(b, "source", source);
    atlas_json_kv_str(b, "updated", ts);
    json_builder_end_object(b);
    root = json_builder_get_root(b);
    json_generator_set_root(g, root);
    json_generator_set_pretty(g, TRUE);
    txt = json_generator_to_data(g, NULL);
    atlas_mkdirs(atlas_state_dir());
    state_path(path, sizeof(path));
    atlas_write_file_atomic(path, txt);
    g_free(txt);
    json_node_unref(root);
    g_object_unref(g);
    g_object_unref(b);
}

/* Genera el preset si falta o tu base cambió después (2 stat, nada más). */
static void ensure_generated(const char *preset, const char *base)
{
    char pp[PATH_MAX], bp[PATH_MAX];
    long long pm, bm;
    if (!strcmp(preset, base) || preset_path(preset, pp, sizeof(pp)) != 0 ||
        preset_path(base, bp, sizeof(bp)) != 0)
        return;
    pm = mtime_ns(pp);
    bm = mtime_ns(bp);
    if (bm >= 0 && (pm < 0 || pm < bm))
        atlas_eq_install(0, 0);
}

/* Carga el preset en EasyEffects si no es el que ya pusimos. */
static void send_preset(const char *preset, const char *family, const char *why, const char *source)
{
    const char *base = atlas_conf_get("eq.base_preset");

    if (!strcmp(preset, eqs.preset) && !strcmp(family, eqs.family) && !eqs.retry)
        return;
    ensure_generated(preset, base);
    if (ee_load_preset(preset) != 0) {
        /* EasyEffects cerrado: se reintenta en la siguiente pasada */
        eqs.retry = 1;
        if (strcmp(eqs.logged_error, preset)) {
            printf("eq: no pude hablar con EasyEffects para cargar %s (¿está abierto?)\n", preset);
            fflush(stdout);
            snprintf(eqs.logged_error, sizeof(eqs.logged_error), "%s", preset);
        }
        return;
    }
    eqs.retry = 0;
    eqs.logged_error[0] = '\0';
    snprintf(eqs.family, sizeof(eqs.family), "%s", family);
    snprintf(eqs.preset, sizeof(eqs.preset), "%s", preset);
    snprintf(eqs.why, sizeof(eqs.why), "%s", why);
    printf("eq: %s → %s (%s)\n", family[0] ? family : "base", preset, why);
    fflush(stdout);
    state_save(source);
}

/* Familia → preset (o el base si la familia no tiene preset). */
static void apply_family(const char *family, const char *why, const char *source)
{
    AtlasEqFamily fams[ATLAS_EQ_MAX_FAMILIES];
    const char *base = atlas_conf_get("eq.base_preset");
    int n;

    /* misma familia y mismo base que la última vez: nada que leer ni enviar */
    if (!eqs.retry && !eqs.neutral && eqs.preset[0] && !strcmp(family, eqs.family) && !strcmp(base, eqs.base))
        return;
    n = atlas_eq_families_load(fams, ATLAS_EQ_MAX_FAMILIES);
    snprintf(eqs.base, sizeof(eqs.base), "%s", base);
    send_preset(atlas_eq_preset_for(fams, n, family, base), family, why, source);
    if (!eqs.retry)
        eqs.neutral = 0;
}

const char *atlas_eq_neutral_preset(const AtlasEqFamily *f, int n, const char *loaded, const char *base,
                                    const char *profile_preset)
{
    int i;

    if (profile_preset && *profile_preset)
        return profile_preset;
    /* solo se deshace lo que puso Atlas: un preset elegido a mano se respeta */
    if (loaded && *loaded && base && strcmp(loaded, base))
        for (i = 0; i < n; i++)
            if (!strcmp(f[i].preset, loaded))
                return base;
    return NULL;
}

/* Lo que suena no tiene familia (navegador, juego, consola de otra época). */
static void apply_neutral(const char *why, const char *source)
{
    AtlasEqFamily fams[ATLAS_EQ_MAX_FAMILIES];
    AudioProfile p;
    const char *preset, *base = atlas_conf_get("eq.base_preset");
    int n = atlas_eq_families_load(fams, ATLAS_EQ_MAX_FAMILIES);

    memset(&p, 0, sizeof(p));
    if (!eqs.profile[0] || profile_load(eqs.profile, &p) != 0)
        p.easyeffects_preset[0] = '\0';
    preset = atlas_eq_neutral_preset(fams, n, eqs.preset, base, p.easyeffects_preset);
    snprintf(eqs.base, sizeof(eqs.base), "%s", base);
    if (preset && atlas_safe_name(preset)) {
        send_preset(preset, "", why, source);
        if (!eqs.retry)
            eqs.neutral = 1;
    }
}

/* Familia según la fuente actual. changed = otro programa o perfil. */
static void refresh(int changed)
{
    char fam[24] = "", why[256] = "";

    switch (eqs.have_winner ? eqs.kind : ATLAS_EQ_SRC_NONE) {
    case ATLAS_EQ_SRC_MPD: {
        int r;
        /* MPD solo se consulta cuando avisa de un cambio, o mientras se
         * espera la respuesta de internet para esta canción */
        if (!eqs.mpd_dirty && !eqs.pending_since && !eqs.retry)
            return;
        r = atlas_np_mpd_family(fam, sizeof(fam), why, sizeof(why));
        if (r == ATLAS_NP_ERROR)
            return;   /* MPD no responde: se deja como está */
        eqs.mpd_dirty = 0;
        if (r == ATLAS_NP_PENDING) {
            /* mientras contesta internet se deja el preset que haya (un
             * cambio en vez de dos); si no contesta, el preset base */
            if (!eqs.pending_since)
                eqs.pending_since = atlas_now_ms();
            if (atlas_now_ms() - eqs.pending_since < EQ_ONLINE_WAIT_MS)
                return;
            eqs.pending_since = 0;
            fam[0] = '\0';
            snprintf(why, sizeof(why), "internet no contestó");
        } else {
            eqs.pending_since = 0;
        }
        apply_family(fam, why[0] ? why : "género desconocido", "mpd");
        return;
    }
    case ATLAS_EQ_SRC_RETRO:
        /* el módulo retro guarda su respuesta: mirar cada pasada es barato */
        if (atlas_np_retro_family(eqs.winner.pid, eqs.winner.binary, eqs.winner.title,
                                  fam, sizeof(fam), why, sizeof(why)) == ATLAS_NP_FAMILY)
            apply_family(fam, why, "retro");
        else if (changed || eqs.retry || eqs.family[0])
            apply_neutral(why[0] ? why : "consola sin preset propio", "retro");
        return;
    default:
        if (changed || eqs.retry)
            apply_neutral("sin género para este programa", "-");
        return;
    }
}

void atlas_eq_update(const char *profile, const AtlasAutoStream *winner)
{
    int kind, changed;

    if (!atlas_conf_bool("eq.enabled") || !winner || !profile)
        return;
    kind = atlas_eq_source_kind(profile, winner);
    /* cambió la fuente (otro programa u otro perfil): hay que mirar de nuevo */
    changed = !eqs.have_winner || kind != eqs.kind || winner->pid != eqs.winner.pid ||
              strcmp(profile, eqs.profile);
    if (changed) {
        eqs.mpd_dirty = 1;
        eqs.pending_since = 0;
    }
    eqs.kind = kind;
    eqs.winner = *winner;
    eqs.have_winner = 1;
    snprintf(eqs.profile, sizeof(eqs.profile), "%s", profile);
    refresh(changed);
}

void atlas_eq_on_mpd_change(int mask)
{
    if (mask & ATLAS_MPD_DATABASE)
        atlas_np_forget();
    if (!(mask & ATLAS_MPD_PLAYER) || !atlas_conf_bool("eq.enabled"))
        return;
    eqs.mpd_dirty = 1;
    eqs.pending_since = 0;
    if (eqs.have_winner && eqs.kind == ATLAS_EQ_SRC_MPD)
        refresh(0);
}

int atlas_eq_wants_mpd(void)
{
    return eqs.have_winner && eqs.kind == ATLAS_EQ_SRC_MPD && atlas_conf_bool("eq.enabled");
}

/* ============================================================ comando */

static void print_status(void)
{
    char path[PATH_MAX], *txt;
    const char *family = "", *preset = "", *why = "", *updated = "", *source = "";
    JsonParser *p = json_parser_new();

    state_path(path, sizeof(path));
    txt = atlas_read_file(path, 65536);
    if (txt && json_parser_load_from_data(p, txt, -1, NULL) && JSON_NODE_HOLDS_OBJECT(json_parser_get_root(p))) {
        JsonObject *o = json_node_get_object(json_parser_get_root(p));
        family = json_object_has_member(o, "family") ? json_object_get_string_member(o, "family") : "";
        preset = json_object_has_member(o, "preset") ? json_object_get_string_member(o, "preset") : "";
        why = json_object_has_member(o, "why") ? json_object_get_string_member(o, "why") : "";
        updated = json_object_has_member(o, "updated") ? json_object_get_string_member(o, "updated") : "";
        source = json_object_has_member(o, "source") ? json_object_get_string_member(o, "source") : "";
    }
    if (atlas_json_mode) {
        JsonBuilder *b = json_builder_new();
        json_builder_begin_object(b);
        atlas_json_kv_bool(b, "enabled", atlas_conf_bool("eq.enabled"));
        atlas_json_kv_str(b, "base_preset", atlas_conf_get("eq.base_preset"));
        atlas_json_kv_bool(b, "online_lookup", atlas_conf_bool("eq.online_lookup"));
        atlas_json_kv_str(b, "family", family);
        atlas_json_kv_str(b, "preset", preset);
        atlas_json_kv_str(b, "why", why);
        atlas_json_kv_str(b, "source", source);
        atlas_json_kv_str(b, "updated", updated);
        atlas_json_kv_str(b, "easyeffects", atlas_eq_easyeffects_state() == ATLAS_EE_RUNNING ? "running"
                                            : atlas_eq_easyeffects_state() == ATLAS_EE_CLOSED ? "closed" : "missing");
        json_builder_end_object(b);
        atlas_json_print(b);
    } else {
        printf("Ecualizador automático : %s\n", atlas_conf_bool("eq.enabled") ? "activo" : "desactivado");
        printf("Preset base            : %s\n", atlas_conf_get("eq.base_preset"));
        printf("Familia actual         : %s\n", family[0] ? family : "(base)");
        printf("Preset cargado         : %s\n", preset[0] ? preset : "(ninguno aún)");
        printf("Por qué                : %s\n", why[0] ? why : "-");
        printf("Actualizado            : %s\n", updated[0] ? updated : "-");
        printf("Búsqueda en internet   : %s\n", atlas_conf_bool("eq.online_lookup") ? "sí (solo el nombre del artista)" : "no");
        printf("EasyEffects            : %s\n", atlas_eq_easyeffects_text(atlas_eq_easyeffects_state()));
    }
    g_object_unref(p);
    free(txt);
}

static void usage(void)
{
    puts("Uso: audio-profile eq <orden>\n"
         "  status              familia y preset actuales (--json)\n"
         "  on | off            activar o desactivar el ecualizador automático\n"
         "  install [--force]   generar los presets Atlas_* desde tu preset base\n"
         "  base <preset>       usar otro preset de EasyEffects como base\n"
         "  online on|off       buscar en internet el género de artistas desconocidos\n"
         "  why <archivo>       qué familia daría una canción de la biblioteca de MPD\n"
         "  families            familias y presets definidos");
}

int atlas_cmd_eq(int argc, char **argv)
{
    const char *sub = argc > 0 ? argv[0] : "status";

    if (!strcmp(sub, "status")) {
        print_status();
        return 0;
    }
    if (!strcmp(sub, "on") || !strcmp(sub, "off")) {
        int on = !strcmp(sub, "on");
        if (atlas_conf_set("eq.enabled", on ? "yes" : "no") != 0)
            return 1;
        if (!on) {
            /* al apagarlo se vuelve a tu preset base */
            const char *base = atlas_conf_get("eq.base_preset");
            if (ee_load_preset(base) == 0)
                printf("Ecualizador automático desactivado; cargado tu preset base «%s».\n", base);
            else
                printf("Ecualizador automático desactivado (EasyEffects no está abierto).\n");
        } else {
            int w;
            if (atlas_eq_easyeffects_state() == ATLAS_EE_MISSING)
                fprintf(stderr, "Aviso: EasyEffects no está instalado y es necesario para el ecualizador.\n");
            w = atlas_eq_install(0, 1);
            printf("Ecualizador automático activado%s.\n", w < 0 ? " (falta tu preset base)" : "");
        }
        return 0;
    }
    if (!strcmp(sub, "install")) {
        int force = argc > 1 && !strcmp(argv[1], "--force");
        int w;
        if (atlas_eq_easyeffects_state() == ATLAS_EE_MISSING)
            fprintf(stderr, "Aviso: EasyEffects no está instalado; los presets se generan, pero sin él "
                            "no se aplican.\n");
        printf("Generando presets desde «%s»:\n", atlas_conf_get("eq.base_preset"));
        w = atlas_eq_install(force, 1);
        if (w < 0)
            return 1;
        printf("%d preset(s) escritos%s.\n", w, w ? "" : " (ya estaban al día)");
        return 0;
    }
    if (!strcmp(sub, "base") && argc > 1) {
        char path[PATH_MAX];
        if (preset_path(argv[1], path, sizeof(path)) != 0 || !atlas_file_exists(path)) {
            fprintf(stderr, "No existe el preset de salida «%s» en EasyEffects.\n", argv[1]);
            return 1;
        }
        if (atlas_conf_set("eq.base_preset", argv[1]) != 0)
            return 1;
        return atlas_eq_install(1, 1) < 0;
    }
    if (!strcmp(sub, "online") && argc > 1 && (!strcmp(argv[1], "on") || !strcmp(argv[1], "off")))
        return atlas_conf_set("eq.online_lookup", !strcmp(argv[1], "on") ? "yes" : "no") != 0;
    if (!strcmp(sub, "why") && argc > 1) {
        char fam[24], why[256];
        int r = atlas_np_mpd_file_family(argv[1], fam, sizeof(fam), why, sizeof(why));
        if (r == ATLAS_NP_ERROR) {
            fprintf(stderr, "MPD no responde.\n");
            return 1;
        }
        printf("%s\n  familia: %s\n  por qué: %s\n", argv[1],
               r == ATLAS_NP_FAMILY ? fam : r == ATLAS_NP_PENDING ? "(consultando internet)" : "(base)", why);
        return 0;
    }
    if (!strcmp(sub, "families")) {
        AtlasEqFamily f[ATLAS_EQ_MAX_FAMILIES];
        int n = atlas_eq_families_load(f, ATLAS_EQ_MAX_FAMILIES), i;
        for (i = 0; i < n; i++)
            printf("  %-12s %-22s %s\n", f[i].family, f[i].preset, f[i].flat ? "plano" : "sobre tu base");
        return 0;
    }
    usage();
    return 2;
}
