/* Ecualizador por género: familias, curvas, nivel percibido y presets. */
#include <math.h>

#include "test_common.h"

#include "atlas.h"
#include "atlas_eq.h"

#define NEAR(a, b, tol) (fabs((a) - (b)) <= (tol))

static const char *FAMS =
    "# comentario\n"
    "salsa    Atlas_Salsa   relative  40:0 80:+1 120:+1.5 10000:+1\n"
    "retro8   Atlas_Retro   flat\n"
    "malo1    ../x          relative  100:+1\n"        /* preset no seguro */
    "malo2    Atlas_M       relative  abc\n"           /* punto mal escrito */
    "malo3    Atlas_N       raro      100:+1\n"        /* modo desconocido */
    "malo4    Atlas_O       relative\n";                /* relative sin puntos */

/* Preset base mínimo con la forma de EasyEffects 8 (dos efectos, 3 bandas). */
static const char *BASE =
    "{\"output\":{\"blocklist\":[],"
    "\"plugins_order\":[\"bass_loudness#0\",\"equalizer#0\"],"
    "\"bass_loudness#0\":{\"bypass\":false,\"loudness\":-3.0,\"output\":-9.5},"
    "\"equalizer#0\":{\"bypass\":false,\"input-gain\":0.0,\"output-gain\":0.0,\"mode\":\"IIR\","
    "\"num-bands\":3,\"split-channels\":false,"
    "\"left\":{\"band0\":{\"frequency\":60.0,\"gain\":2.0,\"q\":1.0,\"type\":\"Bell\"},"
    "\"band1\":{\"frequency\":1000.0,\"gain\":1.0,\"q\":1.0,\"type\":\"Bell\"},"
    "\"band2\":{\"frequency\":10000.0,\"gain\":3.0,\"q\":1.0,\"type\":\"Bell\"}},"
    "\"right\":{\"band0\":{\"frequency\":60.0,\"gain\":2.0,\"q\":1.0,\"type\":\"Bell\"},"
    "\"band1\":{\"frequency\":1000.0,\"gain\":1.0,\"q\":1.0,\"type\":\"Bell\"},"
    "\"band2\":{\"frequency\":10000.0,\"gain\":3.0,\"q\":1.0,\"type\":\"Bell\"}}}}}";

static AtlasEqFamily fams[ATLAS_EQ_MAX_FAMILIES];
static int nfams;

static void test_parse(void)
{
    AtlasEqFamily f[ATLAS_EQ_MAX_FAMILIES];
    int n;

    nfams = atlas_eq_families_parse(FAMS, fams, ATLAS_EQ_MAX_FAMILIES, 0);
    TEST_ASSERT_EQ_INT(2, nfams);
    TEST_ASSERT_EQ_STR("salsa", fams[0].family);
    TEST_ASSERT_EQ_STR("Atlas_Salsa", fams[0].preset);
    TEST_ASSERT_EQ_INT(0, fams[0].flat);
    TEST_ASSERT_EQ_INT(4, fams[0].npoints);
    TEST_ASSERT(NEAR(fams[0].hz[2], 120.0, 1e-9) && NEAR(fams[0].db[2], 1.5, 1e-9));
    TEST_ASSERT_EQ_INT(1, fams[1].flat);

    /* lo del usuario primero: la familia repetida de fábrica no la pisa */
    n = atlas_eq_families_parse("salsa Mi_Salsa flat\n", f, ATLAS_EQ_MAX_FAMILIES, 0);
    n = atlas_eq_families_parse(FAMS, f, ATLAS_EQ_MAX_FAMILIES, n);
    TEST_ASSERT_EQ_INT(2, n);
    TEST_ASSERT_EQ_STR("Mi_Salsa", f[0].preset);
    TEST_ASSERT_EQ_INT(1, f[0].flat);

    /* tope de familias: no se pasa del máximo */
    TEST_ASSERT_EQ_INT(1, atlas_eq_families_parse(FAMS, f, 1, 0));
    TEST_ASSERT_EQ_INT(0, atlas_eq_families_parse(NULL, f, ATLAS_EQ_MAX_FAMILIES, 0));
}

static void test_lookup(void)
{
    TEST_ASSERT_EQ_STR("Atlas_Salsa", atlas_eq_preset_for(fams, nfams, "salsa", "Musica"));
    TEST_ASSERT_EQ_STR("Musica", atlas_eq_preset_for(fams, nfams, "", "Musica"));
    TEST_ASSERT_EQ_STR("Musica", atlas_eq_preset_for(fams, nfams, "jazz", "Musica"));
    TEST_ASSERT_EQ_STR("Musica", atlas_eq_preset_for(fams, nfams, NULL, "Musica"));
}

static void test_neutral(void)
{
    /* el perfil manda si trae preset */
    TEST_ASSERT_EQ_STR("Gaming_5.1",
                       atlas_eq_neutral_preset(fams, nfams, "Atlas_Salsa", "Musica", "Musica", "Gaming_5.1"));
    /* lo que puso Atlas se deshace: vuelta al base */
    TEST_ASSERT_EQ_STR("Musica", atlas_eq_neutral_preset(fams, nfams, "Atlas_Salsa", "Musica", "Musica", ""));
    TEST_ASSERT_EQ_STR("Musica", atlas_eq_neutral_preset(fams, nfams, "Atlas_Retro", "Musica", "Musica", NULL));
    /* lo elegido a mano, el propio base o nada cargado: no se toca */
    TEST_ASSERT_NULL(atlas_eq_neutral_preset(fams, nfams, "Navegacion", "Musica", "Musica", ""));
    TEST_ASSERT_NULL(atlas_eq_neutral_preset(fams, nfams, "Musica", "Musica", "Musica", ""));
    TEST_ASSERT_NULL(atlas_eq_neutral_preset(fams, nfams, "", "Musica", "Musica", ""));
    TEST_ASSERT_NULL(atlas_eq_neutral_preset(fams, nfams, NULL, "Musica", "Musica", NULL));

    /* con corrección de sala o auriculares, la base que toca es la corregida */
    TEST_ASSERT_EQ_STR(ATLAS_EQ_CORRECTED,
                       atlas_eq_neutral_preset(fams, nfams, "Atlas_Salsa", "Musica", ATLAS_EQ_CORRECTED, ""));
    TEST_ASSERT_EQ_STR(ATLAS_EQ_CORRECTED,
                       atlas_eq_neutral_preset(fams, nfams, "Musica", "Musica", ATLAS_EQ_CORRECTED, ""));
    TEST_ASSERT_NULL(atlas_eq_neutral_preset(fams, nfams, ATLAS_EQ_CORRECTED, "Musica", ATLAS_EQ_CORRECTED, ""));
    /* se quitó la corrección: de la base corregida a la de siempre */
    TEST_ASSERT_EQ_STR("Musica", atlas_eq_neutral_preset(fams, nfams, ATLAS_EQ_CORRECTED, "Musica", "Musica", ""));
    /* lo elegido a mano sigue sin tocarse */
    TEST_ASSERT_NULL(atlas_eq_neutral_preset(fams, nfams, "Navegacion", "Musica", ATLAS_EQ_CORRECTED, ""));
}

static void test_curve(void)
{
    const AtlasEqFamily *s = &fams[0];

    TEST_ASSERT(NEAR(atlas_eq_curve_at(s, 80.0), 1.0, 1e-9));
    TEST_ASSERT(NEAR(atlas_eq_curve_at(s, 120.0), 1.5, 1e-9));
    /* entre 40 (0 dB) y 80 (+1 dB), en escala logarítmica */
    TEST_ASSERT(NEAR(atlas_eq_curve_at(s, 60.0), log(60.0 / 40.0) / log(2.0), 1e-9));
    /* fuera de los puntos: el más cercano */
    TEST_ASSERT(NEAR(atlas_eq_curve_at(s, 20.0), 0.0, 1e-9));
    TEST_ASSERT(NEAR(atlas_eq_curve_at(s, 18000.0), 1.0, 1e-9));
    /* flat y sin puntos: 0 */
    TEST_ASSERT(NEAR(atlas_eq_curve_at(&fams[1], 1000.0), 0.0, 1e-9));
}

static void test_level(void)
{
    double hz[31], g0[31], g3[31], q[31];
    int i;

    /* bandas de tercio de octava, como un ecualizador gráfico */
    for (i = 0; i < 31; i++) {
        hz[i] = 20.0 * pow(2.0, i / 3.0);
        g0[i] = 0.0;
        g3[i] = 3.0;
        q[i] = 4.36;
    }
    TEST_ASSERT(NEAR(atlas_eq_level_db(hz, g0, q, 31), 0.0, 1e-6));
    /* todo +3 dB: sube algo más de 3 dB, porque campanas vecinas de tercio
     * de octava se solapan y suman (≈ 4,1 dB con Q 4,36) */
    TEST_ASSERT(NEAR(atlas_eq_level_db(hz, g3, q, 31), 4.13, 0.05));
    /* el oído pesa poco el sub-bajo: subir 20-40 Hz cuenta mucho menos que 1-2 kHz */
    for (i = 0; i < 31; i++)
        g3[i] = (hz[i] < 45.0) ? 6.0 : 0.0;
    {
        double low = atlas_eq_level_db(hz, g3, q, 31);
        for (i = 0; i < 31; i++)
            g3[i] = (hz[i] > 900.0 && hz[i] < 2200.0) ? 6.0 : 0.0;
        TEST_ASSERT(low < atlas_eq_level_db(hz, g3, q, 31));
    }
    TEST_ASSERT(NEAR(atlas_eq_level_db(hz, g0, q, 0), 0.0, 1e-9));
}

static double member_d(JsonObject *o, const char *k)
{
    return json_object_get_double_member(o, k);
}

static void test_build(void)
{
    char *out = NULL;
    double comp = 0.0;
    JsonParser *p;
    JsonObject *root, *eq, *left, *right;

    /* salsa: banda de 60 Hz = 2 + curva(60); 1 kHz: interpolada; 10 kHz = 3 + 1 */
    TEST_ASSERT_EQ(atlas_eq_build_preset(BASE, &fams[0], NULL, &out, &comp), 0);
    TEST_ASSERT_NOT_NULL(out);
    p = json_parser_new();
    TEST_ASSERT(json_parser_load_from_data(p, out, -1, NULL));
    root = json_object_get_object_member(json_node_get_object(json_parser_get_root(p)), "output");
    eq = json_object_get_object_member(root, "equalizer#0");
    left = json_object_get_object_member(eq, "left");
    right = json_object_get_object_member(eq, "right");
    TEST_ASSERT(NEAR(member_d(json_object_get_object_member(left, "band0"), "gain"),
                     2.0 + atlas_eq_curve_at(&fams[0], 60.0), 0.051));
    TEST_ASSERT(NEAR(member_d(json_object_get_object_member(left, "band2"), "gain"), 4.0, 0.051));
    TEST_ASSERT(NEAR(member_d(json_object_get_object_member(right, "band2"), "gain"), 4.0, 0.051));
    /* sube el ecualizador → se compensa bajando la salida, y se guarda así */
    TEST_ASSERT(comp < 0.0);
    TEST_ASSERT(NEAR(member_d(eq, "output-gain"), comp, 0.051));
    /* el resto queda igual: mismos efectos y mismo bass_loudness, y al final
     * las tres etapas del Smart Volume por software (en pausa) */
    TEST_ASSERT_EQ_INT(5, (int)json_array_get_length(json_object_get_array_member(root, "plugins_order")));
    TEST_ASSERT_EQ_STR("compressor#90", json_array_get_string_element(json_object_get_array_member(root, "plugins_order"), 2));
    TEST_ASSERT_EQ_STR("limiter#90", json_array_get_string_element(json_object_get_array_member(root, "plugins_order"), 4));
    TEST_ASSERT(json_object_get_boolean_member(json_object_get_object_member(root, "compressor#90"), "bypass"));
    TEST_ASSERT(NEAR(member_d(json_object_get_object_member(root, "bass_loudness#0"), "output"), -9.5, 1e-9));
    TEST_ASSERT_EQ_STR("Bell", json_object_get_string_member(json_object_get_object_member(left, "band1"), "type"));
    g_object_unref(p);
    free(out);

    /* retro (flat): ecualizador plano y la salida compensa lo que quitamos */
    TEST_ASSERT_EQ(atlas_eq_build_preset(BASE, &fams[1], NULL, &out, &comp), 0);
    p = json_parser_new();
    TEST_ASSERT(json_parser_load_from_data(p, out, -1, NULL));
    root = json_object_get_object_member(json_node_get_object(json_parser_get_root(p)), "output");
    eq = json_object_get_object_member(root, "equalizer#0");
    left = json_object_get_object_member(eq, "left");
    TEST_ASSERT(NEAR(member_d(json_object_get_object_member(left, "band0"), "gain"), 0.0, 1e-9));
    TEST_ASSERT(NEAR(member_d(json_object_get_object_member(left, "band2"), "gain"), 0.0, 1e-9));
    TEST_ASSERT(comp > 0.0);
    g_object_unref(p);
    free(out);

    /* base sin ecualizador o JSON roto: error, nada a medias */
    out = (char *)"x";
    TEST_ASSERT_EQ(atlas_eq_build_preset("{\"output\":{\"plugins_order\":[\"limiter#0\"]}}", &fams[0], NULL, &out, &comp), -1);
    TEST_ASSERT_NULL(out);
    TEST_ASSERT_EQ(atlas_eq_build_preset("no es json", &fams[0], NULL, &out, &comp), -1);
    TEST_ASSERT_EQ(atlas_eq_build_preset(NULL, &fams[0], NULL, &out, &comp), -1);
}

/* Ganancia de la banda i del canal izquierdo de un preset generado. */
static double band_gain(const char *json, int band, double *balance)
{
    JsonParser *p = json_parser_new();
    JsonObject *eq;
    char key[16];
    double g = -99.0;

    if (json_parser_load_from_data(p, json, -1, NULL)) {
        eq = json_object_get_object_member(
            json_object_get_object_member(json_node_get_object(json_parser_get_root(p)), "output"), "equalizer#0");
        snprintf(key, sizeof(key), "band%d", band);
        g = member_d(json_object_get_object_member(json_object_get_object_member(eq, "left"), key), "gain");
        if (balance)
            *balance = json_object_has_member(eq, "balance") ? member_d(eq, "balance") : 0.0;
    }
    g_object_unref(p);
    return g;
}

/* Diferencia de respuesta (dB) en f entre dos presets generados (canal izquierdo). */
static double response_delta(const char *a_json, const char *b_json, double f)
{
    const char *docs[2] = { a_json, b_json };
    double r[2] = { 0.0, 0.0 };
    int d, i;

    for (d = 0; d < 2; d++) {
        JsonParser *p = json_parser_new();
        if (json_parser_load_from_data(p, docs[d], -1, NULL)) {
            JsonObject *eq = json_object_get_object_member(
                json_object_get_object_member(json_node_get_object(json_parser_get_root(p)), "output"), "equalizer#0");
            JsonObject *left = json_object_get_object_member(eq, "left");
            int bands = (int)member_d(eq, "num-bands");
            for (i = 0; i < bands; i++) {
                char key[16];
                JsonObject *b;
                snprintf(key, sizeof(key), "band%d", i);
                b = json_object_get_object_member(left, key);
                if (member_d(b, "gain") != 0.0)
                    r[d] += atlas_eq_peaking_db(member_d(b, "frequency"), member_d(b, "gain"), member_d(b, "q"), f);
            }
        }
        g_object_unref(p);
    }
    return r[1] - r[0];
}

/* Crossfeed (auriculares): detrás del ecualizador, una sola vez. */
static void test_crossfeed(void)
{
    AtlasTuneCorrection c;
    char *out = NULL, *again = NULL;
    const char *p;

    memset(&c, 0, sizeof(c));
    c.crossfeed = 1;
    TEST_ASSERT(atlas_tune_active(&c));
    TEST_ASSERT_EQ(atlas_eq_build_preset(BASE, &fams[0], &c, &out, NULL), 0);
    TEST_ASSERT(out && strstr(out, "\"crossfeed#0\""));
    p = out ? strstr(out, "\"equalizer#0\",") : NULL;
    TEST_ASSERT(p && strstr(p, "\"crossfeed#0\"") != NULL);   /* en plugins_order, tras el ecualizador */
    TEST_ASSERT(out && strstr(out, "\"fcut\" : 700"));
    /* sobre un preset que ya lo trae: no se duplica */
    TEST_ASSERT_EQ(atlas_eq_build_preset(out, &fams[0], &c, &again, NULL), 0);
    if (again) {
        int count = 0;
        for (p = again; (p = strstr(p, "crossfeed#0")); p++)
            count++;
        TEST_ASSERT_EQ_INT(2, count);   /* en plugins_order y como objeto */
    }
    /* sin crossfeed: nada */
    free(out);
    c.crossfeed = 0;
    TEST_ASSERT_EQ(atlas_eq_build_preset(BASE, &fams[0], &c, &out, NULL), 0);
    TEST_ASSERT(out && !strstr(out, "crossfeed"));
    free(out);
    free(again);
}

static void test_build_corrected(void)
{
    AtlasTuneCorrection c;
    AtlasEqFamily zero;
    char *base = atlas_read_file("presets/easyeffects/Atlas_Base.json", 1 << 22), *plain = NULL, *out = NULL;
    double comp = 0.0, bal = 0.0, worst = 0.0;
    int i;

    TEST_ASSERT_NOT_NULL(base);
    if (!base)
        return;
    memset(&zero, 0, sizeof(zero));
    memset(&c, 0, sizeof(c));
    TEST_ASSERT_EQ(atlas_eq_build_preset(base, &zero, NULL, &plain, &comp), 0);

    /* sala: la respuesta final es la pedida (las bandas se solapan: se ajustan
     * entre todas), también entre bandas; lejos del corte no cambia nada */
    TEST_ASSERT_EQ(atlas_tune_room_parse("63:-4 100:-3", &c), 0);
    TEST_ASSERT_EQ(atlas_eq_build_preset(base, &zero, &c, &out, &comp), 0);
    for (i = 0; i < 200; i++) {
        double f = 25.0 * pow(400.0, i / 199.0);
        double e = fabs(response_delta(plain, out, f) - atlas_tune_at(&c, f));
        if (e > worst)
            worst = e;
    }
    TEST_ASSERT(worst < 1.0);
    TEST_ASSERT(fabs(response_delta(plain, out, 63.0) - atlas_tune_at(&c, 63.0)) < 0.5);
    TEST_ASSERT(fabs(response_delta(plain, out, 1000.0)) < 0.05);
    TEST_ASSERT(comp >= 0.0);   /* se quitan graves: la salida sube (poco: el oído pesa poco los graves) */
    free(out);

    /* auriculares: +1 dB en todo el rango que cubren las bandas */
    memset(&c, 0, sizeof(c));
    c.npoints = 2;
    c.hz[0] = 20.0;
    c.hz[1] = 20000.0;
    c.db[0] = c.db[1] = 1.0;
    TEST_ASSERT_EQ(atlas_eq_build_preset(base, &zero, &c, &out, &comp), 0);
    TEST_ASSERT(fabs(response_delta(plain, out, 100.0) - 1.0) < 0.3);
    TEST_ASSERT(fabs(response_delta(plain, out, 1000.0) - 1.0) < 0.3);
    TEST_ASSERT(fabs(response_delta(plain, out, 5000.0) - 1.0) < 0.3);
    TEST_ASSERT(comp < 0.0);   /* sube todo: se compensa bajando la salida */
    free(out);

    /* plano (retro) también lleva la corrección: la sala no depende del juego */
    memset(&c, 0, sizeof(c));
    atlas_tune_room_parse("63:-4", &c);
    TEST_ASSERT_EQ(atlas_eq_build_preset(BASE, &fams[1], &c, &out, &comp), 0);
    TEST_ASSERT(band_gain(out, 0, NULL) < -1.0);
    TEST_ASSERT(fabs(band_gain(out, 2, NULL)) < 0.05);
    free(out);

    /* el balance se suma al del ecualizador; sin balance no se toca */
    c.balance = -12.5;
    TEST_ASSERT_EQ(atlas_eq_build_preset(BASE, &zero, &c, &out, &comp), 0);
    band_gain(out, 0, &bal);
    TEST_ASSERT(NEAR(bal, -12.5, 1e-9));
    free(out);
    TEST_ASSERT_EQ(atlas_eq_build_preset(BASE, &fams[0], NULL, &out, &comp), 0);
    band_gain(out, 0, &bal);
    TEST_ASSERT(NEAR(bal, 0.0, 1e-9));
    free(out);

    free(plain);
    free(base);
}

static void test_clamp(void)
{
    /* una curva exagerada no puede pasar de ±12 dB por banda */
    AtlasEqFamily big[2];
    char *out = NULL;
    double comp;
    JsonParser *p;
    JsonObject *left;

    TEST_ASSERT_EQ_INT(1, atlas_eq_families_parse("x Atlas_X relative 20:+20 20000:+20\n", big, 2, 0));
    /* más de ±24 en el archivo: línea rechazada */
    TEST_ASSERT_EQ_INT(0, atlas_eq_families_parse("x Atlas_X relative 20:+30\n", big, 2, 0));
    TEST_ASSERT_EQ(atlas_eq_build_preset(BASE, &big[0], NULL, &out, &comp), 0);
    p = json_parser_new();
    TEST_ASSERT(json_parser_load_from_data(p, out, -1, NULL));
    left = json_object_get_object_member(
        json_object_get_object_member(json_object_get_object_member(json_node_get_object(json_parser_get_root(p)),
                                                                    "output"), "equalizer#0"), "left");
    TEST_ASSERT(NEAR(member_d(json_object_get_object_member(left, "band2"), "gain"), 12.0, 1e-9));
    g_object_unref(p);
    free(out);
}

/* Cada salida tiene su base: la de altavoces no sirve para auriculares. */
static void test_output_base(void)
{
    char path[4096], *txt, *out = NULL;
    double comp;

    atlas_mkdirs(atlas_state_dir());
    snprintf(path, sizeof(path), "%s/output.json", atlas_state_dir());
    atlas_write_file_atomic(path, "{\"mode\":\"headphones\"}");
    TEST_ASSERT_EQ_STR("Atlas_Auriculares", atlas_eq_base_name());
    atlas_write_file_atomic(path, "{\"mode\":\"speakers\"}");
    TEST_ASSERT_EQ_STR("Musica", atlas_eq_base_name());
    TEST_ASSERT(atlas_eq_is_base("Musica") && atlas_eq_is_base("Atlas_Auriculares") &&
                atlas_eq_is_base(ATLAS_EQ_CORRECTED));
    TEST_ASSERT(!atlas_eq_is_base("Navegacion") && !atlas_eq_is_base("") && !atlas_eq_is_base(NULL));

    txt = atlas_read_file("presets/easyeffects/Atlas_Auriculares.json", 1 << 22);
    TEST_ASSERT_EQ(atlas_eq_build_preset(txt, &fams[0], NULL, &out, &comp), 0);
    TEST_ASSERT(out && strstr(out, "limiter#0"));
    free(out);
    free(txt);
}

static void test_factory(void)
{
    AtlasEqFamily f[ATLAS_EQ_MAX_FAMILIES];
    char *txt = atlas_read_file("presets/eq/families.conf", 1 << 20);
    int n, i, flat = 0;

    TEST_ASSERT_NOT_NULL(txt);
    if (!txt)
        return;
    n = atlas_eq_families_parse(txt, f, ATLAS_EQ_MAX_FAMILIES, 0);
    free(txt);
    TEST_ASSERT_EQ_INT(8, n);
    for (i = 0; i < n; i++) {
        TEST_ASSERT(!strncmp(f[i].preset, "Atlas_", 6));
        flat += f[i].flat;
    }
    TEST_ASSERT_EQ_INT(2, flat);

    /* el preset base de fábrica sirve para generar todas las familias */
    txt = atlas_read_file("presets/easyeffects/Atlas_Base.json", 1 << 22);
    TEST_ASSERT_NOT_NULL(txt);
    for (i = 0; txt && i < n; i++) {
        char *out = NULL;
        double comp;
        TEST_ASSERT_EQ(atlas_eq_build_preset(txt, &f[i], NULL, &out, &comp), 0);
        free(out);
    }
    free(txt);
}

int main(void)
{
    test_parse();
    test_lookup();
    test_neutral();
    test_curve();
    test_level();
    test_build();
    test_build_corrected();
    test_crossfeed();
    test_clamp();
    test_factory();
    test_output_base();
    return test_summary();
}
