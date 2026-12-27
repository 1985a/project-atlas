#define _GNU_SOURCE
#include <ctype.h>
#include <fnmatch.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <json-glib/json-glib.h>

#include "atlas.h"
#include "atlas_i18n.h"
#include "atlas_genre.h"
#include "atlas_mpd.h"
#include "atlas_nowplaying.h"

#define MPD_TIMEOUT_MS      300       /* MPD es local: si tarda más, no está bien */
#define VOTE_CACHE_SIZE     64        /* votaciones recordadas (artistas y carpetas) */
#define ONLINE_OK_TTL       (90L * 86400)
#define ONLINE_MISS_TTL     (7L * 86400)
#define BACKGROUND_RETRY_MS (5 * 60 * 1000)
#define MAX_PENDING         16
#define RETRO_RECHECK_MS    (30 * 1000)   /* RetroArch puede cambiar de núcleo sin cambiar de pid */
#define MAPS_MAX_BYTES      (8 * 1024 * 1024)
#define RA_CFG_MAX_BYTES    (1024 * 1024)
#define LPL_MAX_BYTES       (4 * 1024 * 1024)
#define MB_TRIES            3
#define MB_RETRY_MS         1500
#define STATION_TIMEOUT_MS  8000      /* igual que el -m de curl */
#define ONLINE_UA           "audio-profile/" ATLAS_VERSION " ( https://github.com/1985a/project-atlas )"

/* ======================================================= puras: artista */

int atlas_np_main_artist(const char *in, char *out, size_t n)
{
    /* separadores de colaboraciones; «&» e «y» no, que son parte de muchos
     * nombres (Simon & Garfunkel, Wisin y Yandel) */
    static const char *const seps[] = { ",", ";", " feat.", " feat ", " ft.", " ft ", " featuring ",
                                        " Feat.", " Feat ", " Ft.", " Featuring ", " x ", " X ",
                                        " vs.", " vs ", " Vs.", " Vs ", " con ", " with ", " With " };
    const char *cut = NULL;
    size_t i, len;

    if (!n)
        return 0;
    out[0] = '\0';
    if (!in)
        return 0;
    for (i = 0; i < sizeof(seps) / sizeof(seps[0]); i++) {
        const char *p = strstr(in, seps[i]);
        if (p && p > in && (!cut || p < cut))
            cut = p;
    }
    len = cut ? (size_t)(cut - in) : strlen(in);
    while (len && isspace((unsigned char)in[len - 1]))
        len--;
    while (len && isspace((unsigned char)*in)) {
        in++;
        len--;
    }
    snprintf(out, n, "%.*s", (int)len, in);
    return cut != NULL && out[0];
}

/* ======================================================= puras: emisoras */

int atlas_np_is_radio(const char *info)
{
    static const char *const schemes[] = { "http://", "https://", "hls+http://", "hls+https://",
                                           "mms://", "mmsh://", "rtsp://", "rtmp://", "icy://" };
    char file[1024], dur[32];
    size_t i;

    if (atlas_mpd_field(info, "file", file, sizeof(file)) != 0)
        return 0;
    for (i = 0; i < sizeof(schemes) / sizeof(schemes[0]); i++)
        if (!strncasecmp(file, schemes[i], strlen(schemes[i])))
            return atlas_mpd_field(info, "duration", dur, sizeof(dur)) != 0 || atof(dur) <= 0;
    return 0;
}

int atlas_np_text_family(const AtlasGenreMap *m, const char *text, char *fam, size_t n)
{
    char norm[256], *word, *save = NULL;

    if (atlas_genre_classify(m, text, fam, n) == ATLAS_GENRE_FAMILY)
        return 1;
    atlas_genre_normalize(text ? text : "", norm, sizeof(norm));
    for (word = strtok_r(norm, " ", &save); word; word = strtok_r(NULL, " ", &save))
        if (atlas_np_informative(word) && atlas_genre_classify(m, word, fam, n) == ATLAS_GENRE_FAMILY)
            return 1;
    if (n)
        fam[0] = '\0';
    return 0;
}

int atlas_np_station_name_family(const AtlasGenreMap *m, const char *name, char *fam, size_t n)
{
    /* géneros que en un nombre suelen ser otra cosa («From the house», «Club Social») */
    static const char *const common[] = { "house", "club", "trap", "drill", "urban", "progressive", "indie",
                                          "hardcore", "emo", "dance", "electric", "romantic" };
    char norm[256], rest[256] = "", *word, *save = NULL;
    size_t i, o = 0;

    atlas_genre_normalize(name ? name : "", norm, sizeof(norm));
    for (word = strtok_r(norm, " ", &save); word; word = strtok_r(NULL, " ", &save)) {
        for (i = 0; i < sizeof(common) / sizeof(common[0]) && strcmp(word, common[i]); i++)
            ;
        if (i == sizeof(common) / sizeof(common[0]))
            o += (size_t)snprintf(rest + o, sizeof(rest) - o, "%s%s", o ? " " : "", word);
    }
    return atlas_np_text_family(m, rest, fam, n);
}

int atlas_np_icy_genre(const char *headers, char *out, size_t n)
{
    static const char key[] = "icy-genre:";
    const char *p = headers;

    if (n)
        out[0] = '\0';
    while (p && *p) {
        size_t len = strcspn(p, "\r\n");
        if (len > sizeof(key) - 1 && !strncasecmp(p, key, sizeof(key) - 1)) {
            const char *v = p + sizeof(key) - 1;
            len -= sizeof(key) - 1;
            while (len && *v == ' ') {
                v++;
                len--;
            }
            snprintf(out, n, "%.*s", (int)len, v);
            p = v;
        }
        p += len;
        p += strspn(p, "\r\n");
    }
    atlas_clean_text(out);
    return out[0] != '\0';
}

void atlas_np_cache_key(const char *artist, char *out, size_t n)
{
    char norm[256];
    unsigned int h = 2166136261u;   /* FNV-1a del nombre normalizado */
    size_t i, o = 0;

    if (!n)
        return;
    atlas_genre_normalize(artist ? artist : "", norm, sizeof(norm));
    for (i = 0; norm[i]; i++) {
        h = (h ^ (unsigned char)norm[i]) * 16777619u;
        if (o + 10 >= n || o >= 60)
            continue;
        if ((norm[i] >= 'a' && norm[i] <= 'z') || (norm[i] >= '0' && norm[i] <= '9'))
            out[o++] = norm[i];
        else if (o && out[o - 1] != '_')
            out[o++] = '_';
    }
    while (o && out[o - 1] == '_')
        o--;
    snprintf(out + o, n - o, "%s%08x", o ? "-" : "", h);
}

/* ==================================================== puras: internet */

int atlas_np_informative(const char *s)
{
    char norm[256];
    int run = 0, i;

    /* escrituras no latinas (japonés, chino, coreano...): la normalización
     * no las conserva, pero un carácter de 3+ bytes ya es un nombre */
    for (i = 0; s && s[i]; i++)
        if ((unsigned char)s[i] >= 0xE0)
            return 1;
    atlas_genre_normalize(s ? s : "", norm, sizeof(norm));
    for (i = 0; norm[i]; i++) {
        unsigned char c = (unsigned char)norm[i];
        run = (c >= 'a' && c <= 'z') ? run + 1 : 0;
        if (run >= 3)
            return 1;
    }
    return 0;
}

static int same_artist(const char *a, const char *b)
{
    char na[256], nb[256];
    atlas_genre_normalize(a, na, sizeof(na));
    atlas_genre_normalize(b, nb, sizeof(nb));
    return na[0] && !strcmp(na, nb);
}

int atlas_np_radio_artist(const char *title, const char *station, char *out, size_t n)
{
    const char *sep = title ? strstr(title, " - ") : NULL;
    char artist[256];

    if (n)
        out[0] = '\0';
    if (!sep || sep == title)
        return 0;
    snprintf(artist, sizeof(artist), "%.*s", (int)(sep - title), title);
    /* «Mi Radio - En directo»: es un anuncio de la emisora, no una canción */
    if (!atlas_np_informative(artist) || (station && same_artist(artist, station)))
        return 0;
    snprintf(out, n, "%s", artist);
    return 1;
}

/* Etiquetas de MusicBrainz → familia con más votos (cuenta de la etiqueta). */
int atlas_np_classify_musicbrainz(const AtlasGenreMap *m, const char *json, char *fam, size_t n)
{
    JsonParser *p;
    JsonArray *arts;
    int r = -1;
    guint i, k;

    if (n)
        fam[0] = '\0';
    if (!json)
        return -1;
    p = json_parser_new();
    if (!json_parser_load_from_data(p, json, -1, NULL) || !JSON_NODE_HOLDS_OBJECT(json_parser_get_root(p)))
        goto out;
    {
        JsonObject *root = json_node_get_object(json_parser_get_root(p));
        if (!json_object_has_member(root, "artists") ||
            !JSON_NODE_HOLDS_ARRAY(json_object_get_member(root, "artists")))
            goto out;
        arts = json_object_get_array_member(root, "artists");
    }
    for (i = 0; i < json_array_get_length(arts); i++) {
        JsonNode *an = json_array_get_element(arts, i);
        JsonObject *a = JSON_NODE_HOLDS_OBJECT(an) ? json_node_get_object(an) : NULL;
        JsonArray *tags;
        char best[ATLAS_GENRE_FAMILY_LEN] = "", names[8][ATLAS_GENRE_FAMILY_LEN];
        long votes[8] = { 0 }, bestv = 0, other_best = 0;
        int nf = 0, j;

        if (!a || !json_object_has_member(a, "score") || json_object_get_int_member(a, "score") < 90)
            continue;   /* MusicBrainz ordena por parecido: el primero bueno manda */
        r = 0;
        if (!json_object_has_member(a, "tags") || !JSON_NODE_HOLDS_ARRAY(json_object_get_member(a, "tags")))
            break;
        tags = json_object_get_array_member(a, "tags");
        for (k = 0; k < json_array_get_length(tags); k++) {
            JsonNode *tn = json_array_get_element(tags, k);
            JsonObject *t = JSON_NODE_HOLDS_OBJECT(tn) ? json_node_get_object(tn) : NULL;
            const char *name;
            char f[ATLAS_GENRE_FAMILY_LEN];
            long c;
            if (!t || !json_object_has_member(t, "name"))
                continue;
            name = json_object_get_string_member(t, "name");
            c = json_object_has_member(t, "count") ? (long)json_object_get_int_member(t, "count") : 0;
            if (c < 1)
                c = 1;
            if (!name)
                continue;
            {
                int cls = atlas_genre_classify(m, name, f, sizeof(f));
                if (cls == ATLAS_GENRE_OTHER && c > other_best)
                    other_best = c;   /* p. ej. «reggae»: género real sin familia */
                if (cls != ATLAS_GENRE_FAMILY)
                    continue;
            }
            for (j = 0; j < nf && strcmp(names[j], f); j++)
                ;
            if (j == nf && nf < 8)
                snprintf(names[nf++], sizeof(names[0]), "%s", f);
            if (j < nf)
                votes[j] += c;
        }
        for (j = 0; j < nf; j++)
            if (votes[j] > bestv ||
                /* empate salsa/tropical: un merenguero suele llevar también
                 * «salsa»; un salsero rara vez «merengue» */
                (votes[j] == bestv && !strcmp(names[j], "tropical") && !strcmp(best, "salsa"))) {
                bestv = votes[j];
                snprintf(best, sizeof(best), "%s", names[j]);
            }
        /* la familia debe pesar al menos como la etiqueta ajena principal */
        if (best[0] && bestv >= other_best) {
            snprintf(fam, n, "%s", best);
            r = 1;
        }
        break;
    }
out:
    g_object_unref(p);
    return r;
}

int atlas_np_classify_itunes(const AtlasGenreMap *m, const char *json, const char *artist,
                             char *fam, size_t n)
{
    JsonParser *p;
    int r = -1;
    guint i;

    if (n)
        fam[0] = '\0';
    if (!json)
        return -1;
    p = json_parser_new();
    if (json_parser_load_from_data(p, json, -1, NULL) && JSON_NODE_HOLDS_OBJECT(json_parser_get_root(p))) {
        JsonObject *root = json_node_get_object(json_parser_get_root(p));
        JsonArray *res = json_object_has_member(root, "results") &&
                                 JSON_NODE_HOLDS_ARRAY(json_object_get_member(root, "results"))
                             ? json_object_get_array_member(root, "results")
                             : NULL;
        for (i = 0; res && i < json_array_get_length(res); i++) {
            JsonNode *en = json_array_get_element(res, i);
            JsonObject *e = JSON_NODE_HOLDS_OBJECT(en) ? json_node_get_object(en) : NULL;
            const char *name, *genre;
            if (!e || !json_object_has_member(e, "artistName") || !json_object_has_member(e, "primaryGenreName"))
                continue;
            name = json_object_get_string_member(e, "artistName");
            genre = json_object_get_string_member(e, "primaryGenreName");
            /* iTunes devuelve lo que más se parezca: solo vale el mismo nombre */
            if (!name || !genre || (artist && !same_artist(name, artist)))
                continue;
            r = atlas_genre_classify(m, genre, fam, n) == ATLAS_GENRE_FAMILY ? 1 : 0;
            break;
        }
    }
    g_object_unref(p);
    return r;
}

/* Mapa de géneros instalado (se carga una vez por proceso). */
static AtlasGenreMap gmap;
static int gmap_loaded;

static const AtlasGenreMap *genre_map(void)
{
    if (!gmap_loaded) {
        atlas_genre_map_load(&gmap);
        gmap_loaded = 1;
    }
    return &gmap;
}

/* ======================================================= puras: retro */

/* "/ruta/snes9x_libretro.so" → "snes9x"; "" si no es un núcleo. */
static void core_name(const char *path, char *out, size_t n)
{
    const char *base = strrchr(path, '/');
    const char *suf;
    base = base ? base + 1 : path;
    suf = strstr(base, "_libretro");
    if (!suf || !strstr(suf, ".so")) {
        if (n)
            out[0] = '\0';
        return;
    }
    snprintf(out, n, "%.*s", (int)(suf - base), base);
}

int atlas_np_libretro_core(const char *maps, char *core, size_t n)
{
    const char *p = maps;

    if (n)
        core[0] = '\0';
    while (p && *p) {
        const char *eol = strchr(p, '\n');
        size_t len = eol ? (size_t)(eol - p) : strlen(p);
        const char *path = memchr(p, '/', len);
        if (path) {
            char line[PATH_MAX], *del;
            snprintf(line, sizeof(line), "%.*s", (int)(len - (size_t)(path - p)), path);
            if ((del = strstr(line, " (deleted)")))
                *del = '\0';
            core_name(line, core, n);
            if (core[0])
                return 1;
        }
        p = eol ? eol + 1 : NULL;
    }
    return 0;
}

int atlas_np_retro_rule(const char *map, const char *kind, const char *value, char *fam, size_t n)
{
    const char *p = map;

    if (n)
        fam[0] = '\0';
    if (!map || !kind || !value || !*value)
        return 0;
    while (*p) {
        const char *eol = strchr(p, '\n');
        size_t len = eol ? (size_t)(eol - p) : strlen(p);
        char line[256], k[16], pat[96], f[32];
        snprintf(line, sizeof(line), "%.*s", (int)(len < sizeof(line) ? len : sizeof(line) - 1), p);
        p += len + (eol ? 1 : 0);
        if (strchr(line, '#'))
            *strchr(line, '#') = '\0';
        if (sscanf(line, "%15s %95s %31s", k, pat, f) != 3 || strcmp(k, kind))
            continue;
        if (fnmatch(pat, value, FNM_CASEFOLD) != 0)
            continue;
        if (!strcmp(f, "multi"))
            return 2;
        if (!strcmp(f, "-"))
            return 3;
        snprintf(fam, n, "%s", f);
        return 1;
    }
    return 0;
}

int atlas_np_history_content(const char *lpl_json, const char *core, char *path, size_t n)
{
    JsonParser *p;
    int r = 0;
    guint i;

    if (n)
        path[0] = '\0';
    if (!lpl_json || !core || !*core)
        return 0;
    p = json_parser_new();
    if (json_parser_load_from_data(p, lpl_json, -1, NULL) && JSON_NODE_HOLDS_OBJECT(json_parser_get_root(p))) {
        JsonObject *root = json_node_get_object(json_parser_get_root(p));
        JsonArray *items = json_object_has_member(root, "items") &&
                                   JSON_NODE_HOLDS_ARRAY(json_object_get_member(root, "items"))
                               ? json_object_get_array_member(root, "items")
                               : NULL;
        /* el historial va del más reciente al más antiguo */
        for (i = 0; items && i < json_array_get_length(items); i++) {
            JsonNode *en = json_array_get_element(items, i);
            JsonObject *e = JSON_NODE_HOLDS_OBJECT(en) ? json_node_get_object(en) : NULL;
            const char *cp, *cont;
            char name[96];
            if (!e || !json_object_has_member(e, "core_path") || !json_object_has_member(e, "path"))
                continue;
            cp = json_object_get_string_member(e, "core_path");
            cont = json_object_get_string_member(e, "path");
            if (!cp || !cont)
                continue;
            core_name(cp, name, sizeof(name));
            if (!strcmp(name, core)) {
                snprintf(path, n, "%s", cont);
                r = 1;
                break;
            }
        }
    }
    g_object_unref(p);
    return r;
}

/* Extensión del juego: "x/Contra (J).nes" → "nes"; "x.zip#Juego.sfc" → "sfc". */
static void content_ext(const char *path, char *out, size_t n)
{
    const char *base = strrchr(path, '#');
    const char *dot;
    size_t i;

    base = base ? base + 1 : path;
    if (strrchr(base, '/'))
        base = strrchr(base, '/') + 1;
    dot = strrchr(base, '.');
    snprintf(out, n, "%s", dot ? dot + 1 : "");
    for (i = 0; out[i]; i++)
        out[i] = (char)tolower((unsigned char)out[i]);
}

/* ================================================ caché de internet */

static void cache_dir(char *buf, size_t n)
{
    const char *x = getenv("ATLAS_CACHE_DIR");
    const char *h = getenv("HOME");
    if (x && *x)
        snprintf(buf, n, "%s/genres", x);
    else if ((x = getenv("XDG_CACHE_HOME")) && *x)
        snprintf(buf, n, "%s/audio-profile/genres", x);
    else
        snprintf(buf, n, "%s/.cache/audio-profile/genres", h ? h : "/tmp");
}

static void cache_path(const char *artist, char *buf, size_t n)
{
    char dir[PATH_MAX], key[96];
    cache_dir(dir, sizeof(dir));
    atlas_np_cache_key(artist, key, sizeof(key));
    snprintf(buf, n, "%s/%s.json", dir, key);
}

/* 1 = familia (fresca), 0 = «no encontrado» fresco, -1 = sin caché válida */
static int cache_read(const char *artist, char *fam, size_t n, char *src, size_t sn)
{
    char path[PATH_MAX + 128], *s;
    JsonParser *p;
    int r = -1;

    if (n)
        fam[0] = '\0';
    if (sn)
        src[0] = '\0';
    cache_path(artist, path, sizeof(path));
    if (!(s = atlas_read_file(path, 65536)))
        return -1;
    p = json_parser_new();
    if (json_parser_load_from_data(p, s, -1, NULL) && JSON_NODE_HOLDS_OBJECT(json_parser_get_root(p))) {
        JsonObject *o = json_node_get_object(json_parser_get_root(p));
        long t = json_object_has_member(o, "time") ? (long)json_object_get_int_member(o, "time") : 0;
        long age = (long)time(NULL) - t;
        const char *f = json_object_has_member(o, "family") ? json_object_get_string_member(o, "family") : NULL;
        const char *so = json_object_has_member(o, "source") ? json_object_get_string_member(o, "source") : NULL;
        if (f && f[0] && age < ONLINE_OK_TTL) {
            snprintf(fam, n, "%s", f);
            r = 1;
        } else if (f && !f[0] && age < ONLINE_MISS_TTL) {
            r = 0;
        }
        snprintf(src, sn, "%s", so ? so : "");
    }
    g_object_unref(p);
    free(s);
    return r;
}

static void cache_write(const char *artist, const char *fam, const char *source)
{
    char dir[PATH_MAX], path[PATH_MAX + 128];
    JsonBuilder *b = json_builder_new();
    JsonGenerator *g = json_generator_new();
    JsonNode *root;
    gchar *txt;

    json_builder_begin_object(b);
    atlas_json_kv_str(b, "artist", artist);
    atlas_json_kv_str(b, "family", fam);
    atlas_json_kv_str(b, "source", source);
    atlas_json_kv_int(b, "time", (long long)time(NULL));
    json_builder_end_object(b);
    root = json_builder_get_root(b);
    json_generator_set_root(g, root);
    json_generator_set_pretty(g, TRUE);
    txt = json_generator_to_data(g, NULL);
    cache_dir(dir, sizeof(dir));
    atlas_mkdirs(dir);
    cache_path(artist, path, sizeof(path));
    atlas_write_file_atomic(path, txt);
    g_free(txt);
    json_node_unref(root);
    g_object_unref(g);
    g_object_unref(b);
}

/* Consulta en línea (solo el nombre del artista). 1 familia, 0 no hay,
 * -1 sin red (no se guarda: se reintentará). */
static int online_lookup(const char *artist, char *fam, size_t n, char *src, size_t sn)
{
    char q[512], *out = NULL;
    const char *a;
    size_t o = 0;
    int r, mb_ok = 0;

    if (n)
        fam[0] = '\0';
    snprintf(src, sn, "-");
    /* MusicBrainz: etiquetas de la comunidad; búsqueda exacta del nombre */
    o = (size_t)snprintf(q, sizeof(q), "query=artist:\"");
    for (a = artist; *a && o + 4 < sizeof(q); a++) {
        if (*a == '"' || *a == '\\')
            q[o++] = '\\';
        q[o++] = *a;
    }
    snprintf(q + o, sizeof(q) - o, "\"");
    /* MusicBrainz contesta 503 a menudo (límite de 1 consulta/s por IP):
     * hasta 2 reintentos espaciados. Es un proceso aparte: esperar no
     * cuesta nada al daemon. */
    for (o = 0; o < MB_TRIES && !mb_ok; o++) {
        if (o)
            atlas_msleep(MB_RETRY_MS);
        free(out);
        out = NULL;
        mb_ok = atlas_runl(&out, 12000, "curl", "-fsS", "-m", "10", "-G", "-A", ONLINE_UA, "--data-urlencode", q,
                           "--data-urlencode", "fmt=json", "--data-urlencode", "limit=3",
                           "https://musicbrainz.org/ws/2/artist/", NULL) == 0;
    }
    if (mb_ok) {
        r = atlas_np_classify_musicbrainz(genre_map(), out, fam, n);
        if (r == 1) {
            snprintf(src, sn, "musicbrainz");
            free(out);
            return 1;
        }
    }
    free(out);
    out = NULL;
    /* iTunes (tienda de México: distingue «Salsa y tropical») */
    snprintf(q, sizeof(q), "term=%s", artist);
    if (atlas_runl(&out, 12000, "curl", "-fsS", "-m", "10", "-G", "-A", ONLINE_UA,
                   "--data-urlencode", q, "--data-urlencode", "entity=musicArtist",
                   "--data-urlencode", "limit=3", "--data-urlencode", "country=mx",
                   "https://itunes.apple.com/search", NULL) == 0) {
        r = atlas_np_classify_itunes(genre_map(), out, artist, fam, n);
        if (r == 1) {
            snprintf(src, sn, "itunes");
            free(out);
            return 1;
        }
    }
    free(out);
    /* «no encontrado» solo si MusicBrainz contestó: si estaba ocupado (503,
     * frecuente) o sin red, no se guarda y se reintenta más tarde */
    return mb_ok ? 0 : -1;
}

/* Lo que se busca es una emisora (URL) y no un artista. */
static int is_station_url(const char *s)
{
    return !strncasecmp(s, "http://", 7) || !strncasecmp(s, "https://", 8);
}

/* Género que anuncia la propia emisora en sus cabeceras. Solo se habla con
 * su servidor (el mismo que ya usa MPD) y se corta al llegar el audio. */
static int station_lookup(const char *url, char *fam, size_t n, char *src, size_t sn)
{
    char genre[256], *out = NULL;

    snprintf(src, sn, "icy-genre");
    /* curl acaba con error a propósito (tamaño máximo): cuentan las cabeceras */
    atlas_runl(&out, STATION_TIMEOUT_MS + 2000, "curl", "-sS", "-g", "-L", "--proto", "=http,https",
               "--proto-redir", "=http,https", "-m", "8", "--max-filesize", "1", "-A", ONLINE_UA,
               "-D", "-", "-o", "/dev/null", "--url", url, NULL);
    atlas_np_icy_genre(out, genre, sizeof(genre));
    free(out);
    return atlas_np_text_family(genre_map(), genre, fam, n);
}

/* Busca y guarda. Una emisora que no dice su género no lo dirá en un rato:
 * se guarda como «no encontrado» también si no contestó. */
static int lookup_and_cache(const char *what, char *fam, size_t n, char *src, size_t sn)
{
    int r = is_station_url(what) ? station_lookup(what, fam, n, src, sn) : online_lookup(what, fam, n, src, sn);
    if (r >= 0)
        cache_write(what, r == 1 ? fam : "", src);
    return r;
}

static char background_cli[PATH_MAX];

void atlas_np_set_background_lookups(const char *cli_path)
{
    snprintf(background_cli, sizeof(background_cli), "%s", cli_path ? cli_path : "");
}

static void lookup_in_background(const char *artist)
{
    static char pending[MAX_PENDING][96];
    static long long launched[MAX_PENDING];
    static int next;
    char subcommand[] = "genre-lookup", name[1024], key[96];
    gchar *argv[] = { background_cli, subcommand, name, NULL };
    int i;

    snprintf(name, sizeof(name), "%s", artist);
    atlas_np_cache_key(artist, key, sizeof(key));
    for (i = 0; i < MAX_PENDING; i++)
        if (!strcmp(pending[i], key) && atlas_now_ms() - launched[i] < BACKGROUND_RETRY_MS)
            return;
    if (!g_spawn_async(NULL, argv, NULL, G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL,
                       NULL, NULL, NULL, NULL))
        return;
    snprintf(pending[next], sizeof(pending[0]), "%s", key);
    launched[next] = atlas_now_ms();
    next = (next + 1) % MAX_PENDING;
}

/* Familia por internet para el artista (o la URL de una emisora). Desde el daemon nunca espera. */
static int online_family(const char *artist, char *fam, size_t n, char *why, size_t wn)
{
    char src[32];
    int r;

    if (!atlas_np_informative(artist) || !atlas_conf_bool("eq.online_lookup"))
        return ATLAS_NP_NONE;
    r = cache_read(artist, fam, n, src, sizeof(src));
    if (r == 1) {
        snprintf(why, wn, _("artista «%s» según %s"), artist, src[0] ? src : "internet");
        return ATLAS_NP_FAMILY;
    }
    if (r == 0) {
        snprintf(why, wn, _("artista «%s»: sin género conocido en internet"), artist);
        return ATLAS_NP_NONE;
    }
    if (!atlas_have_cmd("curl"))
        return ATLAS_NP_NONE;
    if (background_cli[0]) {
        lookup_in_background(artist);
        snprintf(why, wn, _("buscando «%s» en internet"), artist);
        return ATLAS_NP_PENDING;
    }
    r = lookup_and_cache(artist, fam, n, src, sizeof(src));
    if (r == 1) {
        snprintf(why, wn, _("artista «%s» según %s"), artist, src);
        return ATLAS_NP_FAMILY;
    }
    snprintf(why, wn, r == 0 ? _("artista «%s»: sin género conocido en internet") : _("artista «%s»: sin red"),
             artist);
    return ATLAS_NP_NONE;
}

int atlas_cmd_genre_lookup(int argc, char **argv)
{
    char fam[32], src[32], artist[1024];
    int r;

    if (argc < 1 || !argv[0][0]) {
        fprintf(stderr, _("Uso: audio-profile genre-lookup <artista>\n"));
        return 2;
    }
    snprintf(artist, sizeof(artist), "%s", argv[0]);
    if (!atlas_np_informative(artist)) {
        fprintf(stderr, _("«%s» no parece un nombre de artista.\n"), artist);
        return 2;
    }
    r = lookup_and_cache(artist, fam, sizeof(fam), src, sizeof(src));
    if (atlas_json_mode) {
        JsonBuilder *b = json_builder_new();
        json_builder_begin_object(b);
        atlas_json_kv_str(b, "artist", artist);
        atlas_json_kv_str(b, "family", r == 1 ? fam : "");
        atlas_json_kv_str(b, "source", src);
        atlas_json_kv_bool(b, "network", r >= 0);
        json_builder_end_object(b);
        atlas_json_print(b);
    } else if (r == 1) {
        printf("%s → %s (%s)\n", artist, fam, src);
    } else {
        printf("%s → %s\n", artist,
               r == 0 ? _("sin género conocido") : _("MusicBrainz ocupado o sin red (no se guarda; se reintentará)"));
    }
    return r == 1 ? 0 : 1;
}

/* =================================================== MPD: votaciones */

typedef struct {
    char key[256];
    char fam[ATLAS_GENRE_FAMILY_LEN];
    int result;            /* ATLAS_GENRE_* */
} VoteEntry;

static VoteEntry artist_votes[VOTE_CACHE_SIZE], dir_votes[VOTE_CACHE_SIZE];
static int artist_next, dir_next;

static struct {
    char track[2048];          /* qué suena (track_id) */
    int radio;
    char fam[ATLAS_GENRE_FAMILY_LEN];
    char why[256];
    char online_artist[256];   /* si espera a internet: qué artista */
    int result;
    int valid;
} song;

void atlas_np_forget(void)
{
    memset(artist_votes, 0, sizeof(artist_votes));
    memset(dir_votes, 0, sizeof(dir_votes));
    artist_next = dir_next = 0;
    song.valid = 0;
}

/* Votación con caché; -2 si MPD falló (no se guarda). */
static int vote(AtlasMpd *c, VoteEntry *tab, int *next, const char *tag, const char *op,
                const char *value, char *fam, size_t n)
{
    char arg[2048], cmd[2100], *reply = NULL;
    int i, r;

    for (i = 0; i < VOTE_CACHE_SIZE; i++)
        if (tab[i].key[0] && !strcmp(tab[i].key, value)) {
            snprintf(fam, n, "%s", tab[i].fam);
            return tab[i].result;
        }
    if (strlen(value) >= sizeof(tab[0].key) ||
        atlas_mpd_filter_arg(tag, op, value, arg, sizeof(arg)) != 0)
        return ATLAS_GENRE_NONE;
    snprintf(cmd, sizeof(cmd), "count %s group genre", arg);
    if (atlas_mpd_command(c, cmd, &reply, MPD_TIMEOUT_MS) < 0) {
        free(reply);
        return -2;
    }
    r = atlas_genre_vote(genre_map(), reply, fam, n);
    free(reply);
    snprintf(tab[*next].key, sizeof(tab[0].key), "%s", value);
    snprintf(tab[*next].fam, sizeof(tab[0].fam), "%s", r == ATLAS_GENRE_FAMILY ? fam : "");
    tab[*next].result = r;
    *next = (*next + 1) % VOTE_CACHE_SIZE;
    return r;
}

/* Qué suena: el archivo y, en una emisora, también lo que anuncia (la URL
 * no cambia de una canción a otra). */
static void track_id(const char *info, int radio, char *out, size_t n)
{
    char file[1024], artist[256] = "", title[512] = "", name[256] = "";

    atlas_mpd_field(info, "file", file, sizeof(file));
    if (radio) {
        atlas_mpd_field(info, "Artist", artist, sizeof(artist));
        atlas_mpd_field(info, "Title", title, sizeof(title));
        atlas_mpd_field(info, "Name", name, sizeof(name));
    }
    snprintf(out, n, radio ? "%s\n%s\n%s\n%s" : "%s", file, name, artist, title);
}

/* Cadena para una emisora: siempre acaba en una familia (o esperando). */
static int resolve_radio(AtlasMpd *c, const char *info, char *fam, size_t n, char *why, size_t wn)
{
    char file[1024], genre[256], name[256], title[512], artist[256], main_artist[256], label[256];
    const char *host;
    int r;

    atlas_mpd_field(info, "file", file, sizeof(file));
    atlas_mpd_field(info, "Genre", genre, sizeof(genre));
    atlas_mpd_field(info, "Name", name, sizeof(name));
    atlas_mpd_field(info, "Title", title, sizeof(title));
    atlas_mpd_field(info, "Artist", artist, sizeof(artist));
    host = strstr(file, "://");
    host = host ? host + 3 : file;
    if (name[0])
        snprintf(label, sizeof(label), "%s", name);
    else
        snprintf(label, sizeof(label), "%.*s", (int)strcspn(host, "/?"), host);

    /* 1. la emisora dice qué pone: etiqueta o cabecera del servidor */
    if (atlas_np_text_family(genre_map(), genre, fam, n)) {
        snprintf(why, wn, _("etiqueta «%s»"), genre);
        return ATLAS_NP_FAMILY;
    }
    if (is_station_url(file)) {
        r = online_family(file, fam, n, why, wn);
        if (r == ATLAS_NP_FAMILY)
            snprintf(why, wn, _("género que anuncia la emisora «%s»"), label);
        if (r == ATLAS_NP_PENDING) {
            snprintf(why, wn, _("preguntando el género a la emisora «%s»"), label);
            snprintf(fam, n, "%s", ATLAS_NP_RADIO);
        }
        if (r != ATLAS_NP_NONE)
            return r;
    }
    /* 2. la canción que suena ahora */
    if (artist[0] || atlas_np_radio_artist(title, name, artist, sizeof(artist))) {
        atlas_np_main_artist(artist, main_artist, sizeof(main_artist));
        r = main_artist[0] ? vote(c, artist_votes, &artist_next, "Artist", "==", main_artist, fam, n)
                           : ATLAS_GENRE_NONE;
        if (r == -2)
            return ATLAS_NP_ERROR;
        if (r == ATLAS_GENRE_FAMILY) {
            snprintf(why, wn, _("otras canciones de «%s»"), main_artist);
            return ATLAS_NP_FAMILY;
        }
        r = online_family(main_artist, fam, n, why, wn);
        if (r == ATLAS_NP_PENDING)
            snprintf(fam, n, "%s", ATLAS_NP_RADIO);
        if (r != ATLAS_NP_NONE)
            return r;
    }
    /* 3. el nombre, que cada cual elige como quiere: solo si no hay nada mejor */
    if (atlas_np_station_name_family(genre_map(), name, fam, n)) {
        snprintf(why, wn, _("nombre de la emisora «%s»"), label);
        return ATLAS_NP_FAMILY;
    }
    /* 4. sin más pistas: el preset pensado para radio */
    snprintf(fam, n, "%s", ATLAS_NP_RADIO);
    snprintf(why, wn, _("emisora «%s» sin género conocido"), label);
    return ATLAS_NP_FAMILY;
}

/* Cadena completa para una canción (respuesta de currentsong o lsinfo). */
static int resolve(AtlasMpd *c, const char *info, char *fam, size_t n, char *why, size_t wn, char *online_artist,
                   size_t on)
{
    char file[1024], genre[256], artist[256], main_artist[256], dir[1024], *slash;
    int r, tag_other, artist_other = 0;

    online_artist[0] = '\0';
    if (atlas_np_is_radio(info))
        return resolve_radio(c, info, fam, n, why, wn);
    atlas_mpd_field(info, "file", file, sizeof(file));
    atlas_mpd_field(info, "Genre", genre, sizeof(genre));
    atlas_mpd_field(info, "Artist", artist, sizeof(artist));
    if (!artist[0])
        atlas_mpd_field(info, "AlbumArtist", artist, sizeof(artist));
    if (!file[0]) {
        snprintf(why, wn, _("MPD no está reproduciendo nada"));
        return ATLAS_NP_NONE;
    }
    /* 1. extensión y carpetas: tus carpetas (Salsa/, Merengue/...) son una
     * clasificación hecha a mano, más fiable que etiquetas descargadas */
    if (atlas_genre_from_path(genre_map(), file, fam, n) == ATLAS_GENRE_FAMILY) {
        snprintf(why, wn, _("ruta del archivo"));
        return ATLAS_NP_FAMILY;
    }
    /* 2. etiqueta de género */
    r = atlas_genre_classify(genre_map(), genre, fam, n);
    if (r == ATLAS_GENRE_FAMILY) {
        snprintf(why, wn, _("etiqueta «%s»"), genre);
        return ATLAS_NP_FAMILY;
    }
    /* etiqueta sin familia: puede ser un género real (reggae, jazz) o
     * basura («::.R!V!.::»); el artista o la carpeta deciden, y si no,
     * preset base con esta razón */
    tag_other = r == ATLAS_GENRE_OTHER;
    if (tag_other && atlas_np_informative(genre)) {
        snprintf(why, wn, _("etiqueta «%s» (sin preset propio)"), genre);
        return ATLAS_NP_NONE;
    }
    /* 3. el resto de canciones del artista */
    atlas_np_main_artist(artist, main_artist, sizeof(main_artist));
    if (artist[0]) {
        r = vote(c, artist_votes, &artist_next, "Artist", "==", artist, fam, n);
        if (r == ATLAS_GENRE_NONE && strcmp(main_artist, artist) && main_artist[0])
            r = vote(c, artist_votes, &artist_next, "Artist", "==", main_artist, fam, n);
        if (r == -2)
            return ATLAS_NP_ERROR;
        if (r == ATLAS_GENRE_FAMILY) {
            snprintf(why, wn, _("otras canciones de «%s»"), main_artist[0] ? main_artist : artist);
            return ATLAS_NP_FAMILY;
        }
        /* sin ganador claro (pocas etiquetas o mezcladas): sigue la cadena */
        artist_other = r == ATLAS_GENRE_OTHER;
    }
    /* 4. el resto de la carpeta */
    snprintf(dir, sizeof(dir), "%s", file);
    if ((slash = strrchr(dir, '/'))) {
        *slash = '\0';
        r = vote(c, dir_votes, &dir_next, "base", NULL, dir, fam, n);
        if (r == -2)
            return ATLAS_NP_ERROR;
        if (r == ATLAS_GENRE_FAMILY) {
            snprintf(why, wn, _("otras canciones de la carpeta"));
            return ATLAS_NP_FAMILY;
        }
    }
    /* 5. internet (caché; si falta, consulta aparte) */
    if (main_artist[0] || artist[0]) {
        snprintf(online_artist, on, "%s", main_artist[0] ? main_artist : artist);
        r = online_family(online_artist, fam, n, why, wn);
        if (r != ATLAS_NP_PENDING)
            online_artist[0] = '\0';
        if (r != ATLAS_NP_NONE)
            return r;
    }
    if (tag_other)
        snprintf(why, wn, _("etiqueta «%s» (sin preset propio)"), genre);
    else if (artist_other)
        snprintf(why, wn, _("«%s»: géneros sin familia o mezclados"), main_artist[0] ? main_artist : artist);
    else if (!why[0] && artist[0] && !atlas_conf_bool("eq.online_lookup"))
        snprintf(why, wn, _("«%s» sin género conocido (búsqueda en internet desactivada)"),
                 main_artist[0] ? main_artist : artist);
    else if (!why[0])
        snprintf(why, wn, _("sin género, artista ni carpeta conocidos"));
    return ATLAS_NP_NONE;
}

static int mpd_open(AtlasMpd *c)
{
    const char *where = atlas_conf_get("eq.mpd");
    return atlas_mpd_connect(c, where && *where ? where : NULL, MPD_TIMEOUT_MS);
}

int atlas_np_mpd_family(char *fam, size_t n, char *why, size_t wn)
{
    AtlasMpd c;
    char *info = NULL, track[2048];
    int r, radio;

    if (n)
        fam[0] = '\0';
    if (wn)
        why[0] = '\0';
    if (mpd_open(&c) != 0)
        return ATLAS_NP_ERROR;
    if (atlas_mpd_command(&c, "currentsong", &info, MPD_TIMEOUT_MS) < 0) {
        free(info);
        atlas_mpd_close(&c);
        return ATLAS_NP_ERROR;
    }
    radio = atlas_np_is_radio(info);
    track_id(info, radio, track, sizeof(track));
    /* una emisora que espera a internet repasa su cadena entera: tras el
     * género de la emisora aún puede tocarle al artista (todo con caché) */
    if (song.valid && track[0] && !strcmp(track, song.track) &&
        !(song.radio && song.result == ATLAS_NP_PENDING)) {
        /* misma canción (pausa, salto dentro de ella...): sin más consultas,
         * salvo mirar si internet ya contestó */
        if (song.result == ATLAS_NP_PENDING) {
            char sf[ATLAS_GENRE_FAMILY_LEN], sw[256];
            int o = online_family(song.online_artist, sf, sizeof(sf), sw, sizeof(sw));
            if (o != ATLAS_NP_PENDING) {
                song.result = o;
                snprintf(song.fam, sizeof(song.fam), "%s", o == ATLAS_NP_FAMILY ? sf : "");
                snprintf(song.why, sizeof(song.why), "%s", sw);
            }
        }
        snprintf(fam, n, "%s", song.fam);
        snprintf(why, wn, "%s", song.why);
        free(info);
        atlas_mpd_close(&c);
        return song.result;
    }
    r = resolve(&c, info, fam, n, why, wn, song.online_artist, sizeof(song.online_artist));
    free(info);
    atlas_mpd_close(&c);
    if (r != ATLAS_NP_ERROR) {
        snprintf(song.track, sizeof(song.track), "%s", track);
        song.radio = radio;
        snprintf(song.fam, sizeof(song.fam), "%s", r == ATLAS_NP_FAMILY || r == ATLAS_NP_PENDING ? fam : "");
        snprintf(song.why, sizeof(song.why), "%s", why);
        song.result = r;
        song.valid = track[0] != '\0';
    }
    return r;
}

int atlas_np_mpd_file_family(const char *file, char *fam, size_t n, char *why, size_t wn)
{
    AtlasMpd c;
    char arg[2100], cmd[2200], *info = NULL, online[256];
    int r;

    if (n)
        fam[0] = '\0';
    if (wn)
        why[0] = '\0';
    if (atlas_mpd_quote(file, arg, sizeof(arg)) != 0)
        return ATLAS_NP_ERROR;
    snprintf(cmd, sizeof(cmd), "lsinfo %s", arg);
    if (mpd_open(&c) != 0)
        return ATLAS_NP_ERROR;
    /* una emisora no está en la biblioteca: se decide con su URL */
    snprintf(arg, sizeof(arg), "file: %s\n", file);
    if (atlas_np_is_radio(arg)) {
        r = resolve_radio(&c, arg, fam, n, why, wn);
        atlas_mpd_close(&c);
        return r;
    }
    if (atlas_mpd_command(&c, cmd, &info, MPD_TIMEOUT_MS) < 0 || atlas_mpd_reply_end(info) < 0) {
        snprintf(why, wn, _("MPD no conoce ese archivo"));
        free(info);
        atlas_mpd_close(&c);
        return ATLAS_NP_NONE;
    }
    r = resolve(&c, info, fam, n, why, wn, online, sizeof(online));
    free(info);
    atlas_mpd_close(&c);
    return r;
}

/* ============================================== MPD: espera de eventos */

static AtlasMpd idle_conn = { .fd = -1 };

int atlas_np_idle_fd(void)
{
    if (idle_conn.fd >= 0)
        return idle_conn.fd;
    if (mpd_open(&idle_conn) != 0) {
        idle_conn.fd = -1;
        return -1;
    }
    if (atlas_mpd_idle_start(&idle_conn) != 0) {
        atlas_mpd_close(&idle_conn);
        idle_conn.fd = -1;
        return -1;
    }
    return idle_conn.fd;
}

int atlas_np_idle_handle(void)
{
    int r;

    if (idle_conn.fd < 0)
        return -1;
    r = atlas_mpd_idle_read(&idle_conn);
    if (r < 0) {
        atlas_np_idle_close();
        return -1;
    }
    if (!(r & ATLAS_MPD_IDLE_DONE))
        return 0;   /* respuesta a medias: esperar al resto */
    if (atlas_mpd_idle_start(&idle_conn) != 0) {
        atlas_np_idle_close();
        return r & ~ATLAS_MPD_IDLE_DONE;   /* lo leído vale; se reabrirá luego */
    }
    return r & ~ATLAS_MPD_IDLE_DONE;
}

int atlas_np_idle_is_open(void)
{
    return idle_conn.fd >= 0;
}

void atlas_np_idle_close(void)
{
    if (idle_conn.fd >= 0)
        atlas_mpd_close(&idle_conn);
    idle_conn.fd = -1;
}

/* ============================================================ retro */

static char *read_retro_map(void)
{
    char path[PATH_MAX], *user, *fact, *all;
    size_t lu, lf;

    snprintf(path, sizeof(path), "%s/retro.map", atlas_config_dir());
    user = atlas_read_file(path, 65536);
    snprintf(path, sizeof(path), "%s/rules/retro.map", atlas_data_dir());
    fact = atlas_read_file(path, 65536);
    lu = user ? strlen(user) : 0;
    lf = fact ? strlen(fact) : 0;
    all = malloc(lu + lf + 2);
    if (all)
        snprintf(all, lu + lf + 2, "%s\n%s", user ? user : "", fact ? fact : "");
    free(user);
    free(fact);
    return all;
}

/* Ruta del historial de RetroArch (de su configuración). */
static void retroarch_history_path(char *out, size_t n)
{
    const char *h = getenv("HOME"), *x = getenv("XDG_CONFIG_HOME");
    char cfg[PATH_MAX], *txt, *line, *save = NULL;

    snprintf(out, n, "%s/.config/retroarch/content_history.lpl", h ? h : "");
    snprintf(cfg, sizeof(cfg), "%s/retroarch/retroarch.cfg", x && *x ? x : "");
    if (!(x && *x))
        snprintf(cfg, sizeof(cfg), "%s/.config/retroarch/retroarch.cfg", h ? h : "");
    if (!(txt = atlas_read_file(cfg, RA_CFG_MAX_BYTES)))
        return;
    for (line = strtok_r(txt, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        char *q1, *q2;
        if (strncmp(line, "content_history_path", 20) || !(q1 = strchr(line, '"')) || !(q2 = strrchr(line, '"')) ||
            q2 <= q1 + 1)
            continue;
        *q2 = '\0';
        q1++;
        if (q1[0] == '~' && q1[1] == '/')
            snprintf(out, n, "%s/%s", h ? h : "", q1 + 2);
        else
            snprintf(out, n, "%s", q1);
        break;
    }
    free(txt);
}

/* Extensión del juego por la línea de comandos (último argumento con punto). */
static void cmdline_ext(int pid, char *ext, size_t n)
{
    char path[64], *buf;
    size_t len = 0, i;
    FILE *f;

    if (n)
        ext[0] = '\0';
    snprintf(path, sizeof(path), "/proc/%d/cmdline", pid);
    if (!(f = fopen(path, "r")))
        return;
    buf = malloc(65536);
    if (buf)
        len = fread(buf, 1, 65535, f);
    fclose(f);
    if (!buf)
        return;
    buf[len] = '\0';
    for (i = 0; i < len; i += strlen(buf + i) + 1) {
        const char *arg = buf + i;
        char e[16];
        if (i == 0 || arg[0] == '-')
            continue;
        content_ext(arg, e, sizeof(e));
        if (e[0] && strlen(e) <= 5 && strcmp(e, "so") && strcmp(e, "cfg"))
            snprintf(ext, n, "%s", e);
    }
    free(buf);
}

int atlas_np_retro_family(int pid, const char *binary, const char *title,
                          char *fam, size_t n, char *why, size_t wn)
{
    static int last_pid = -1, last_r;
    static char last_bin[96], last_title[256], last_fam[ATLAS_GENRE_FAMILY_LEN], last_why[256];
    static long long last_at;
    char *map, core[96] = "", ext[16] = "";
    int r = 0;

    /* solo se vuelve a mirar si cambió el programa o su título, o cada 30 s
     * (RetroArch cambia de núcleo sin cambiar de pid) */
    if (pid == last_pid && !strcmp(binary ? binary : "", last_bin) && !strcmp(title ? title : "", last_title) &&
        atlas_now_ms() - last_at < RETRO_RECHECK_MS) {
        snprintf(fam, n, "%s", last_fam);
        snprintf(why, wn, "%s", last_why);
        return last_r;
    }
    if (n)
        fam[0] = '\0';
    snprintf(why, wn, _("consola sin preset propio"));
    map = read_retro_map();
    if (pid > 0) {
        char path[64], *maps;
        snprintf(path, sizeof(path), "/proc/%d/maps", pid);
        maps = atlas_read_file(path, MAPS_MAX_BYTES);
        atlas_np_libretro_core(maps, core, sizeof(core));
        free(maps);
    }
    if (core[0]) {
        r = atlas_np_retro_rule(map, "core", core, fam, n);
        if (r == 2) {
            char hist[PATH_MAX], *lpl, content[PATH_MAX];
            cmdline_ext(pid, ext, sizeof(ext));
            if (!ext[0]) {
                retroarch_history_path(hist, sizeof(hist));
                lpl = atlas_read_file(hist, LPL_MAX_BYTES);
                if (atlas_np_history_content(lpl, core, content, sizeof(content)))
                    content_ext(content, ext, sizeof(ext));
                free(lpl);
            }
            r = atlas_np_retro_rule(map, "ext", ext, fam, n);
            snprintf(why, wn, _("RetroArch, núcleo %s, juego .%s"), core, ext[0] ? ext : "?");
        } else {
            snprintf(why, wn, _("RetroArch, núcleo %s"), core);
        }
    } else if (binary && *binary) {
        r = atlas_np_retro_rule(map, "bin", binary, fam, n);
        if (r == 2) {
            if (pid > 0)
                cmdline_ext(pid, ext, sizeof(ext));
            r = atlas_np_retro_rule(map, "ext", ext, fam, n);
            snprintf(why, wn, _("%s, juego .%s"), binary, ext[0] ? ext : "?");
        } else {
            snprintf(why, wn, _("emulador %s"), binary);
        }
    }
    free(map);
    if (r != 1 && n)
        fam[0] = '\0';
    if (r == 3) {
        size_t l = strlen(why);
        snprintf(why + l, wn > l ? wn - l : 0, _(" (consola moderna, no 8/16 bits)"));
    }
    last_r = r == 1 ? ATLAS_NP_FAMILY : r == 3 ? ATLAS_NP_MODERN : ATLAS_NP_NONE;
    last_pid = pid;
    snprintf(last_bin, sizeof(last_bin), "%s", binary ? binary : "");
    snprintf(last_title, sizeof(last_title), "%s", title ? title : "");
    snprintf(last_fam, sizeof(last_fam), "%s", r == 1 ? fam : "");
    snprintf(last_why, sizeof(last_why), "%s", why);
    last_at = atlas_now_ms();
    return last_r;
}
