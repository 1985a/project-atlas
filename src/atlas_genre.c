#define _GNU_SOURCE
#include <ctype.h>
#include <fnmatch.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "atlas.h"
#include "atlas_genre.h"

#define GENRE_MAP_MAX_BYTES (256 * 1024)
#define VOTE_MIN_SONGS      2      /* una sola canción no define a un artista */
#define VOTE_MAX_FAMILIES   32

/* ======================================================== normalización */

/* Letra sin acento para los caracteres UTF-8 de dos bytes C3 xx (Latin-1),
 * que es lo que traen las etiquetas en español. 0 = no es letra. */
static char latin1_base(unsigned char second)
{
    static const char map[] =
        /* 80 */ "aaaaaaaceeeeiiii" /* 90 */ "dnooooo ouuuuy  "
        /* A0 */ "aaaaaaaceeeeiiii" /* B0 */ "dnooooo ouuuuy y";
    char c;

    if (second < 0x80 || second > 0xBF)
        return 0;
    c = map[second - 0x80];
    return c == ' ' ? 0 : c;
}

void atlas_genre_normalize(const char *in, char *out, size_t n)
{
    const unsigned char *p = (const unsigned char *)(in ? in : "");
    size_t o = 0;
    int pending_space = 0;

    if (!n)
        return;
    /* «(17)Rock»: el número de ID3v1 delante del nombre sobra */
    while (*p == ' ')
        p++;
    if (*p == '(') {
        const unsigned char *q = p + 1;
        while (isdigit(*q))
            q++;
        if (q > p + 1 && *q == ')' && q[1])
            p = q + 1;
    }
    for (; *p && o + 1 < n; p++) {
        char c = 0;
        if (*p < 0x80) {
            if (isalnum(*p))
                c = (char)tolower(*p);
        } else if (*p == 0xC3 && p[1]) {
            c = latin1_base(p[1]);
            p++;
        }
        if (!c) {
            pending_space = o > 0;
            continue;
        }
        if (pending_space) {
            if (o + 2 >= n)
                break;
            out[o++] = ' ';
            pending_space = 0;
        }
        out[o++] = c;
    }
    out[o] = '\0';
}

/* ================================================================= mapa */

static int map_add(AtlasGenreMap *m, const char *family, const char *pattern)
{
    if (m->n == m->cap) {
        int cap = m->cap ? m->cap * 2 : 128;
        AtlasGenreRule *r = realloc(m->rules, (size_t)cap * sizeof(*r));
        if (!r)
            return -1;
        m->rules = r;
        m->cap = cap;
    }
    snprintf(m->rules[m->n].family, sizeof(m->rules[0].family), "%s", family);
    snprintf(m->rules[m->n].pattern, sizeof(m->rules[0].pattern), "%s", pattern);
    m->n++;
    return 0;
}

/* Un patrón se guarda ya normalizado, salvo los comodines y "ext:". */
static void normalize_pattern(const char *raw, char *out, size_t n)
{
    size_t o = 0;

    if (!strncmp(raw, "ext:", 4)) {
        snprintf(out, n, "ext:");
        o = 4;
        for (raw += 4; *raw && o + 1 < n; raw++)
            out[o++] = (char)tolower((unsigned char)*raw);
        out[o] = '\0';
        return;
    }
    for (; *raw && o + 1 < n; raw++) {
        unsigned char c = (unsigned char)*raw;
        if (c == '_')
            out[o++] = ' ';
        else if (c == '*' || c == '?')
            out[o++] = (char)c;
        else
            out[o++] = (char)tolower(c);
    }
    out[o] = '\0';
}

static int family_name_ok(const char *f)
{
    return !strcmp(f, "-") || atlas_safe_name(f);
}

int atlas_genre_map_parse(AtlasGenreMap *m, const char *text)
{
    char *copy, *line, *save = NULL;

    if (!text)
        return 0;
    copy = strdup(text);
    if (!copy)
        return -1;
    for (line = strtok_r(copy, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        char *tok, *tsave = NULL, family[ATLAS_GENRE_FAMILY_LEN];
        char *hash = strchr(line, '#');
        if (hash)
            *hash = '\0';
        tok = strtok_r(line, " \t\r", &tsave);
        if (!tok || strlen(tok) >= sizeof(family) || !family_name_ok(tok))
            continue;
        snprintf(family, sizeof(family), "%s", tok);
        while ((tok = strtok_r(NULL, " \t\r", &tsave))) {
            char pat[ATLAS_GENRE_PATTERN_LEN];
            normalize_pattern(tok, pat, sizeof(pat));
            if (pat[0] && map_add(m, family, pat) != 0) {
                free(copy);
                return -1;
            }
        }
    }
    free(copy);
    return 0;
}

static void load_file(AtlasGenreMap *m, const char *path)
{
    char *txt = atlas_read_file(path, GENRE_MAP_MAX_BYTES);
    if (txt)
        atlas_genre_map_parse(m, txt);
    free(txt);
}

int atlas_genre_map_load(AtlasGenreMap *m)
{
    char path[PATH_MAX];

    snprintf(path, sizeof(path), "%s/genres.map", atlas_config_dir());
    load_file(m, path);
    snprintf(path, sizeof(path), "%s/rules/genres.map", atlas_data_dir());
    load_file(m, path);
    return m->n > 0 ? 0 : -1;
}

void atlas_genre_map_free(AtlasGenreMap *m)
{
    free(m->rules);
    m->rules = NULL;
    m->n = m->cap = 0;
}

/* ============================================================ clasificar */

/* Los géneros ID3v1 (y la extensión de Winamp) que caen en nuestras
 * familias. Los demás números no se traducen y no informan. */
static const char *id3v1_name(int id)
{
    static const struct { int id; const char *name; } t[] = {
        { 1, "classic rock" }, { 7, "hip hop" }, { 9, "metal" }, { 13, "pop" },
        { 15, "rap" }, { 17, "rock" }, { 18, "techno" }, { 31, "trance" },
        { 35, "house" }, { 43, "punk" }, { 52, "electronic" }, { 79, "hard rock" },
        { 121, "punk rock" }, { 137, "heavy metal" }, { 142, "merengue" }, { 143, "salsa" },
    };
    size_t i;
    for (i = 0; i < sizeof(t) / sizeof(t[0]); i++)
        if (t[i].id == id)
            return t[i].name;
    return NULL;
}

/* Clasifica un trozo ya normalizado. */
static int classify_normalized(const AtlasGenreMap *m, const char *g, char *out, size_t n)
{
    int i;

    if (!g[0])
        return ATLAS_GENRE_NONE;
    for (i = 0; i < m->n; i++) {
        const AtlasGenreRule *r = &m->rules[i];
        if (!strncmp(r->pattern, "ext:", 4) || fnmatch(r->pattern, g, 0) != 0)
            continue;
        if (!strcmp(r->family, "-"))
            return ATLAS_GENRE_NONE;
        snprintf(out, n, "%s", r->family);
        return ATLAS_GENRE_FAMILY;
    }
    return ATLAS_GENRE_OTHER;
}

static int all_digits(const char *s)
{
    if (!*s)
        return 0;
    for (; *s; s++)
        if (!isdigit((unsigned char)*s))
            return 0;
    return 1;
}

/* Un trozo de etiqueta: número ID3v1, o texto normalizado. */
static int classify_part(const AtlasGenreMap *m, const char *part, char *out, size_t n)
{
    char norm[128], digits[16];
    const char *p = part;
    size_t d = 0;

    while (*p == ' ' || *p == '(')
        p++;
    while (isdigit((unsigned char)*p) && d + 1 < sizeof(digits))
        digits[d++] = *p++;
    digits[d] = '\0';
    while (*p == ' ' || *p == ')')
        p++;
    if (d && !*p) {
        const char *name = id3v1_name(atoi(digits));
        if (!name)
            return ATLAS_GENRE_NONE;   /* número que no traducimos: no informa */
        return classify_normalized(m, name, out, n);
    }
    atlas_genre_normalize(part, norm, sizeof(norm));
    if (all_digits(norm))
        return ATLAS_GENRE_NONE;       /* «2005», «254»: años o códigos */
    return classify_normalized(m, norm, out, n);
}

int atlas_genre_classify(const AtlasGenreMap *m, const char *raw, char *out, size_t n)
{
    char buf[256], *part, *save = NULL;
    int best = ATLAS_GENRE_NONE;

    if (n)
        out[0] = '\0';
    if (!m || !raw || !*raw)
        return ATLAS_GENRE_NONE;
    snprintf(buf, sizeof(buf), "%s", raw);
    /* "Pop/Rock", "Latin; Salsa", "Salsa, Timba": cada parte por separado */
    for (part = strtok_r(buf, ";/,|", &save); part; part = strtok_r(NULL, ";/,|", &save)) {
        int r = classify_part(m, part, out, n);
        if (r == ATLAS_GENRE_FAMILY)
            return r;
        if (r > best)
            best = r;
    }
    if (n)
        out[0] = '\0';
    return best;
}

/* ================================================================= ruta */

static int classify_extension(const AtlasGenreMap *m, const char *name, char *out, size_t n)
{
    const char *dot = strrchr(name, '.');
    char ext[16];
    size_t i;
    int r;

    if (!dot || !dot[1] || strlen(dot + 1) >= sizeof(ext))
        return ATLAS_GENRE_NONE;
    for (i = 0; dot[1 + i]; i++)
        ext[i] = (char)tolower((unsigned char)dot[1 + i]);
    ext[i] = '\0';
    for (r = 0; r < m->n; r++)
        if (!strncmp(m->rules[r].pattern, "ext:", 4) && !strcmp(m->rules[r].pattern + 4, ext)) {
            if (!strcmp(m->rules[r].family, "-"))
                return ATLAS_GENRE_NONE;
            snprintf(out, n, "%s", m->rules[r].family);
            return ATLAS_GENRE_FAMILY;
        }
    return ATLAS_GENRE_NONE;
}

int atlas_genre_from_path(const AtlasGenreMap *m, const char *path, char *out, size_t n)
{
    char buf[PATH_MAX], *slash;
    int i, ncomp = 0;
    char *comp[64];

    if (n)
        out[0] = '\0';
    if (!m || !path || !*path)
        return ATLAS_GENRE_NONE;
    snprintf(buf, sizeof(buf), "%s", path);

    /* gme publica cada pista como «juego.nsf/3»: el archivo es el anterior */
    slash = strrchr(buf, '/');
    if (slash && all_digits(slash + 1)) {
        *slash = '\0';
        slash = strrchr(buf, '/');
    }
    if (classify_extension(m, slash ? slash + 1 : buf, out, n) == ATLAS_GENRE_FAMILY)
        return ATLAS_GENRE_FAMILY;
    if (!slash)
        return ATLAS_GENRE_NONE;
    *slash = '\0';   /* fuera el nombre del archivo */

    for (comp[ncomp++] = buf, slash = buf; (slash = strchr(slash, '/')) && ncomp < 64; ) {
        *slash++ = '\0';
        comp[ncomp++] = slash;
    }
    for (i = ncomp - 1; i >= 0; i--) {
        char norm[128];
        atlas_genre_normalize(comp[i], norm, sizeof(norm));
        if (classify_normalized(m, norm, out, n) == ATLAS_GENRE_FAMILY)
            return ATLAS_GENRE_FAMILY;
    }
    if (n)
        out[0] = '\0';
    return ATLAS_GENRE_NONE;
}

/* ============================================================= votación */

int atlas_genre_vote(const AtlasGenreMap *m, const char *reply, char *out, size_t n)
{
    char fam[VOTE_MAX_FAMILIES][ATLAS_GENRE_FAMILY_LEN];
    long votes[VOTE_MAX_FAMILIES] = {0}, informative = 0, best = 0;
    int nf = 0, i, besti = -1, cls = ATLAS_GENRE_NONE;
    char cur[ATLAS_GENRE_FAMILY_LEN] = "";
    const char *p = reply;

    if (n)
        out[0] = '\0';
    if (!m || !reply || strncmp(reply, "ACK", 3) == 0)
        return ATLAS_GENRE_NONE;
    while (*p) {
        const char *eol = strchr(p, '\n');
        size_t len = eol ? (size_t)(eol - p) : strlen(p);
        char line[256];

        snprintf(line, sizeof(line), "%.*s", (int)(len < sizeof(line) ? len : sizeof(line) - 1), p);
        if (!strncmp(line, "Genre: ", 7) || !strcmp(line, "Genre:")) {
            cls = atlas_genre_classify(m, line + (line[6] ? 7 : 6), cur, sizeof(cur));
        } else if (!strncmp(line, "songs: ", 7) && cls != ATLAS_GENRE_NONE) {
            long songs = atol(line + 7);
            informative += songs;
            if (cls == ATLAS_GENRE_FAMILY) {
                for (i = 0; i < nf && strcmp(fam[i], cur); i++)
                    ;
                if (i == nf && nf < VOTE_MAX_FAMILIES)
                    snprintf(fam[nf++], sizeof(fam[0]), "%s", cur);
                if (i < nf)
                    votes[i] += songs;
            }
            cls = ATLAS_GENRE_NONE;   /* un "songs" por género */
        }
        p += len + (eol ? 1 : 0);
    }
    for (i = 0; i < nf; i++)
        if (votes[i] > best) {
            best = votes[i];
            besti = i;
        }
    if (informative < VOTE_MIN_SONGS)
        return ATLAS_GENRE_NONE;
    if (besti < 0 || best < VOTE_MIN_SONGS || best * 2 < informative)
        return ATLAS_GENRE_OTHER;
    snprintf(out, n, "%s", fam[besti]);
    return ATLAS_GENRE_FAMILY;
}
