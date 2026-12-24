#include <string.h>
#include "test_common.h"
#include "atlas.h"
#include "atlas_smartvol.h"

static void test_modes(void)
{
    AtlasSvParams p;

    TEST_ASSERT_EQ_INT(ATLAS_SV_NORMAL, atlas_sv_mode_parse("normal"));
    TEST_ASSERT_EQ_INT(ATLAS_SV_LOUD, atlas_sv_mode_parse("loud"));
    TEST_ASSERT_EQ_INT(ATLAS_SV_LOUD, atlas_sv_mode_parse("fuerte"));
    TEST_ASSERT_EQ_INT(ATLAS_SV_NIGHT, atlas_sv_mode_parse("noche"));
    TEST_ASSERT_EQ_INT(-1, atlas_sv_mode_parse("x"));
    TEST_ASSERT_EQ_INT(-1, atlas_sv_mode_parse(NULL));
    TEST_ASSERT_EQ_STR("night", atlas_sv_mode_name(ATLAS_SV_NIGHT));

    /* Normal: el nivel decide cuánto sube lo flojo (74 = defecto de Creative) */
    atlas_sv_params(ATLAS_SV_NORMAL, 74, &p);
    TEST_ASSERT(p.boost > 22.1 && p.boost < 22.3);
    TEST_ASSERT(p.ceiling < 0.0);
    atlas_sv_params(ATLAS_SV_NORMAL, 0, &p);
    TEST_ASSERT(p.boost == 0.0);
    atlas_sv_params(ATLAS_SV_NORMAL, 500, &p);   /* fuera de rango: se recorta */
    TEST_ASSERT(p.boost == 30.0);
    /* Fuerte y Noche no dependen del nivel, como en el chip */
    {
        AtlasSvParams a, b;
        atlas_sv_params(ATLAS_SV_NIGHT, 10, &a);
        atlas_sv_params(ATLAS_SV_NIGHT, 90, &b);
        TEST_ASSERT(a.boost == b.boost);
        TEST_ASSERT(a.ratio_down > 6.0);   /* Noche: los picos muy contenidos */
        TEST_ASSERT(a.ceiling <= -3.0);
    }
    TEST_ASSERT(atlas_sv_is_game("retro"));
    TEST_ASSERT(atlas_sv_is_game("fps"));
    TEST_ASSERT(!atlas_sv_is_game("music"));
    TEST_ASSERT(!atlas_sv_is_game(""));
    TEST_ASSERT(!atlas_sv_is_game(NULL));
}

static int count(const char *hay, const char *needle)
{
    int n = 0;
    for (const char *p = hay; (p = strstr(p, needle)); p += strlen(needle))
        n++;
    return n;
}

static void test_inject(void)
{
    AtlasSvParams p;
    char *out = NULL, *again = NULL;
    const char *base = "{\"output\":{\"blocklist\":[],\"plugins_order\":[\"equalizer#0\",\"limiter#0\"],"
                       "\"equalizer#0\":{\"bypass\":false},\"limiter#0\":{\"threshold\":-1.0}}}";

    atlas_sv_params(ATLAS_SV_NORMAL, 74, &p);
    TEST_ASSERT_EQ_INT(1, atlas_sv_inject_text(base, &p, 0, &out));
    TEST_ASSERT_NOT_NULL(out);
    /* al final y en orden; lo tuyo (también tu limitador) queda delante y sin tocar */
    TEST_ASSERT_NOT_NULL(strstr(out, "\"limiter#0\",\n            \"compressor#90\""));
    TEST_ASSERT(strstr(out, "\"compressor#90\",") < strstr(out, "\"compressor#91\","));
    TEST_ASSERT_NOT_NULL(strstr(out, "\"mode\" : \"Boosting\""));
    TEST_ASSERT_NOT_NULL(strstr(out, "\"mode\" : \"Downward\""));
    TEST_ASSERT_NOT_NULL(strstr(out, "\"threshold\" : -1.0"));
    TEST_ASSERT_EQ_INT(3, count(out, "\"bypass\" : true"));   /* en pausa: las tres nuestras */

    /* otra vez igual: nada que cambiar (no se reescriben archivos) */
    TEST_ASSERT_EQ_INT(0, atlas_sv_inject_text(out, &p, 0, &again));
    TEST_ASSERT_NULL(again);
    /* activar: cambian solo los bypass, sin duplicar etapas */
    TEST_ASSERT_EQ_INT(1, atlas_sv_inject_text(out, &p, 1, &again));
    TEST_ASSERT_EQ_INT(1, count(again, "\"compressor#90\" : {"));
    TEST_ASSERT_EQ_INT(1, count(again, "\"limiter#90\" : {"));
    TEST_ASSERT_EQ_INT(0, count(again, "\"bypass\" : true"));
    g_free(again);
    again = NULL;

    /* alguien movió una etapa al medio: vuelve al final */
    {
        const char *moved = "{\"output\":{\"plugins_order\":[\"compressor#91\",\"equalizer#0\"],"
                            "\"equalizer#0\":{}}}";
        TEST_ASSERT_EQ_INT(1, atlas_sv_inject_text(moved, &p, 0, &again));
        TEST_ASSERT(strstr(again, "\"equalizer#0\",") < strstr(again, "\"compressor#90\""));
        TEST_ASSERT_EQ_INT(1, count(again, "\"compressor#91\",") + count(again, "\"compressor#91\"\n"));
        g_free(again);
        again = NULL;
    }
    /* sin cadena de salida: no se toca */
    TEST_ASSERT_EQ_INT(-1, atlas_sv_inject_text("{\"input\":{}}", &p, 0, &again));
    TEST_ASSERT_EQ_INT(-1, atlas_sv_inject_text("no es json", &p, 0, &again));
    TEST_ASSERT_NULL(again);
    g_free(out);
}

int main(void)
{
    test_modes();
    test_inject();
    return test_summary();
}
