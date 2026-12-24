#define _GNU_SOURCE
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <json-glib/json-glib.h>

#include "atlas.h"
#include "atlas_i18n.h"

static const char *const LANGS[] = { "es", "en", NULL };

static int known(const char *code)
{
    int i;
    for (i = 0; LANGS[i]; i++)
        if (code && !strcmp(code, LANGS[i]))
            return 1;
    return 0;
}

const char *atlas_lang_pick(const char *configured, const char *lc_all, const char *lc_messages, const char *lang)
{
    const char *env[3];
    int i, j;

    if (known(configured))
        return configured;
    if (!configured || strcmp(configured, "auto") != 0)
        return ATLAS_LANG_SOURCE;
    env[0] = lc_all, env[1] = lc_messages, env[2] = lang;
    for (i = 0; i < 3; i++) {
        if (!env[i] || !env[i][0])
            continue;
        for (j = 0; LANGS[j]; j++)
            if (!strncasecmp(env[i], LANGS[j], 2))
                return LANGS[j];
        break;   /* un idioma que Atlas no habla: inglés */
    }
    return "en";
}

static const char *lang_now;
static char catalog_path[PATH_MAX];
static GHashTable *catalog;

static void setup(void)
{
    const char *env = getenv("ATLAS_LANG");
    const char *conf = env && *env ? env : atlas_conf_get("ui.language");
    JsonParser *p;

    if (lang_now)
        return;
    lang_now = atlas_lang_pick(conf, getenv("LC_ALL"), getenv("LC_MESSAGES"), getenv("LANG"));
    if (!strcmp(lang_now, ATLAS_LANG_SOURCE))
        return;
    snprintf(catalog_path, sizeof(catalog_path), "%s/i18n/%s.json", atlas_data_dir(), lang_now);
    catalog = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    p = json_parser_new();
    if (json_parser_load_from_file(p, catalog_path, NULL) && JSON_NODE_HOLDS_OBJECT(json_parser_get_root(p))) {
        JsonObject *o = json_node_get_object(json_parser_get_root(p));
        JsonObjectIter it;
        const char *k;
        JsonNode *v;
        json_object_iter_init(&it, o);
        while (json_object_iter_next(&it, &k, &v))
            if (JSON_NODE_HOLDS_VALUE(v) && json_node_get_value_type(v) == G_TYPE_STRING &&
                *json_node_get_string(v))
                g_hash_table_insert(catalog, g_strdup(k), g_strdup(json_node_get_string(v)));
    }
    g_object_unref(p);
}

const char *atlas_tr(const char *text)
{
    const char *t;
    if (!text)
        return text;
    setup();
    if (!catalog || !(t = g_hash_table_lookup(catalog, text)))
        return text;
    return t;
}

const char *atlas_lang(void)
{
    setup();
    return lang_now;
}

const char *atlas_lang_catalog(void)
{
    setup();
    return catalog ? catalog_path : "";
}

int atlas_cmd_lang(int argc, char **argv)
{
    const char *sub = argc > 0 ? argv[0] : "status";

    if (!strcmp(sub, "es") || !strcmp(sub, "en") || !strcmp(sub, "auto")) {
        if (atlas_conf_set("ui.language", sub) != 0) {
            fprintf(stderr, "%s\n", _("No pude guardar el idioma."));
            return 1;
        }
        /* el daemon y la bandeja hablan en el idioma con el que arrancaron */
        atlas_runl(NULL, 15000, "systemctl", "--user", "try-restart", "audio-profile-watch.service",
                   "atlas-tray.service", NULL);
        lang_now = NULL;
        if (catalog) {
            g_hash_table_destroy(catalog);
            catalog = NULL;
        }
        printf(_("Idioma: %s. La ventana de Atlas lo usará al volver a abrirla.\n"), atlas_lang());
        return 0;
    }
    if (strcmp(sub, "status") != 0) {
        fprintf(stderr, "%s\n", _("Uso: audio-profile lang [status | es | en | auto]"));
        return 2;
    }
    if (atlas_json_mode) {
        JsonBuilder *b = json_builder_new();
        json_builder_begin_object(b);
        atlas_json_kv_str(b, "language", atlas_lang());
        atlas_json_kv_str(b, "setting", atlas_conf_get("ui.language"));
        atlas_json_kv_str(b, "catalog", atlas_lang_catalog());
        json_builder_end_object(b);
        atlas_json_print(b);
        return 0;
    }
    printf(_("Idioma              : %s (ajuste: %s)\n"), atlas_lang(), atlas_conf_get("ui.language"));
    return 0;
}
