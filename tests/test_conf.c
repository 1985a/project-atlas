/* atlas.conf: un proceso largo (el daemon watch) debe ver los cambios que
 * hacen la GUI, la CLI o una edición a mano, sin reiniciarse. */
#include "test_common.h"

#include <stdio.h>
#include <unistd.h>

#include "atlas.h"

static void write_conf(const char *body)
{
    char path[4096], tmp[4096];
    FILE *f;

    atlas_mkdirs(atlas_config_dir());
    snprintf(path, sizeof(path), "%s/atlas.conf", atlas_config_dir());
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    f = fopen(tmp, "w");          /* igual que la GUI: escribir y renombrar */
    fputs(body, f);
    fclose(f);
    rename(tmp, path);
}

static void test_reload_on_change(void)
{
    char path[4096];

    write_conf("output.follow_jack=yes\n");
    TEST_ASSERT_EQ_INT(1, atlas_conf_bool("output.follow_jack"));

    write_conf("output.follow_jack=no\n");
    TEST_ASSERT_EQ_INT(0, atlas_conf_bool("output.follow_jack"));

    /* misma longitud y mismo segundo: debe notarse igual */
    write_conf("output.follow_jack=on\n");
    TEST_ASSERT_EQ_INT(1, atlas_conf_bool("output.follow_jack"));

    /* borrar el archivo vuelve a los valores de fábrica */
    snprintf(path, sizeof(path), "%s/atlas.conf", atlas_config_dir());
    unlink(path);
    TEST_ASSERT_EQ_INT(1, atlas_conf_bool("output.follow_jack"));
    write_conf("output.follow_jack=no\n");
    TEST_ASSERT_EQ_INT(0, atlas_conf_bool("output.follow_jack"));
}

static void test_set(void)
{
    char path[4096], *txt;

    snprintf(path, sizeof(path), "%s/atlas.conf", atlas_config_dir());
    write_conf("# mis ajustes\n\nbase.enforce = yes\neq.enabled=yes\n");
    TEST_ASSERT_EQ_INT(0, atlas_conf_set("eq.enabled", "no"));
    TEST_ASSERT_EQ_INT(0, atlas_conf_bool("eq.enabled"));
    TEST_ASSERT_EQ_INT(0, atlas_conf_set("eq.base_preset", "Mi Preset"));
    TEST_ASSERT_EQ_STR("Mi Preset", atlas_conf_get("eq.base_preset"));
    txt = atlas_read_file(path, 4096);
    /* comentarios, líneas en blanco y el resto, intactos; la clave, sustituida */
    TEST_ASSERT_EQ_STR("# mis ajustes\n\nbase.enforce = yes\neq.enabled=no\neq.base_preset=Mi Preset\n", txt);
    free(txt);
    /* claves o valores que romperían el archivo */
    TEST_ASSERT_EQ_INT(-1, atlas_conf_set("a=b", "x"));
    TEST_ASSERT_EQ_INT(-1, atlas_conf_set("eq.mpd", "x\ny=1"));
    TEST_ASSERT_EQ_INT(-1, atlas_conf_set("", "x"));
    /* sin archivo: se crea con su cabecera */
    unlink(path);
    TEST_ASSERT_EQ_INT(0, atlas_conf_set("eq.enabled", "yes"));
    txt = atlas_read_file(path, 4096);
    TEST_ASSERT(txt && strstr(txt, "eq.enabled=yes\n") && txt[0] == '#');
    free(txt);
}

int main(void)
{
    test_reload_on_change();
    test_set();
    return test_summary();
}
