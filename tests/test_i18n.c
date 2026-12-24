#include <stdlib.h>
#include <string.h>
#include "test_common.h"
#include "atlas.h"
#include "atlas_i18n.h"

static void test_pick(void)
{
    /* lo elegido manda */
    TEST_ASSERT_EQ_STR("es", atlas_lang_pick("es", "en_US.UTF-8", NULL, "en_US.UTF-8"));
    TEST_ASSERT_EQ_STR("en", atlas_lang_pick("en", NULL, NULL, "es_DO.UTF-8"));
    /* sin ajuste o con uno raro: español (el idioma del código) */
    TEST_ASSERT_EQ_STR("es", atlas_lang_pick(NULL, NULL, NULL, "en_US.UTF-8"));
    TEST_ASSERT_EQ_STR("es", atlas_lang_pick("klingon", NULL, NULL, "en_US.UTF-8"));
    /* auto: el del sistema, con la prioridad de POSIX */
    TEST_ASSERT_EQ_STR("es", atlas_lang_pick("auto", NULL, NULL, "es_ES.UTF-8"));
    TEST_ASSERT_EQ_STR("en", atlas_lang_pick("auto", NULL, NULL, "en_GB.UTF-8"));
    TEST_ASSERT_EQ_STR("es", atlas_lang_pick("auto", "es_MX.UTF-8", "en_US", "en_US"));
    TEST_ASSERT_EQ_STR("en", atlas_lang_pick("auto", "", "en_US", "es_ES"));
    /* auto con un idioma que Atlas no habla: inglés */
    TEST_ASSERT_EQ_STR("en", atlas_lang_pick("auto", NULL, NULL, "fr_FR.UTF-8"));
    TEST_ASSERT_EQ_STR("en", atlas_lang_pick("auto", NULL, NULL, NULL));
}

static void test_catalog(void)
{
    char dir[] = "/tmp/atlas-i18n-XXXXXX", path[512];
    FILE *f;

    TEST_ASSERT(mkdtemp(dir) != NULL);
    snprintf(path, sizeof(path), "%s/profiles", dir);
    TEST_ASSERT(atlas_mkdirs(path) == 0);
    snprintf(path, sizeof(path), "%s/hardware", dir);
    TEST_ASSERT(atlas_mkdirs(path) == 0);
    snprintf(path, sizeof(path), "%s/i18n", dir);
    TEST_ASSERT(atlas_mkdirs(path) == 0);
    snprintf(path, sizeof(path), "%s/i18n/en.json", dir);
    f = fopen(path, "w");
    TEST_ASSERT(f != NULL);
    fputs("{\"Perfil aplicado.\": \"Profile applied.\", \"vacía\": \"\"}\n", f);
    fclose(f);
    setenv("ATLAS_DATA_DIR", dir, 1);
    setenv("ATLAS_LANG", "en", 1);

    TEST_ASSERT_EQ_STR("en", atlas_lang());
    TEST_ASSERT_EQ_STR("Profile applied.", _("Perfil aplicado."));
    /* sin traducción (o vacía): sale en español, nunca roto */
    TEST_ASSERT_EQ_STR("Frase nueva", _("Frase nueva"));
    TEST_ASSERT_EQ_STR("vacía", _("vacía"));
    TEST_ASSERT(_(NULL) == NULL);
    TEST_ASSERT(strstr(atlas_lang_catalog(), "i18n/en.json") != NULL);
}

int main(void)
{
    test_pick();
    test_catalog();
    return test_summary();
}
