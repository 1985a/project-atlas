/*
 * Pruebas de tiempo real y micrófono (atlas_rt). Los valores son los del
 * caso real del 22-12-2026: client.conf de 2021 sin module-rt y el preset
 * Voz_Limpia_C920 que borraba el 43 % de la voz.
 */
#include <unistd.h>

#include "test_common.h"

#include "atlas.h"
#include "atlas_rt.h"

static void test_stat(void)
{
    int prio = -1;
    /* hilo data-loop.0 de EasyEffects: SCHED_FIFO (1), prioridad 83 */
    const char *fifo = "625216 (data-loop.0) S 1398 625088 625088 0 -1 4194368 35016 0 3 0 20121 4373 0 0 -84 0 24 0 "
                       "32807324 2339946496 143153 18446744073709551615 94540391927808 94540401886157 "
                       "140728222961296 0 0 0 0 4096 16386 1 0 0 -1 5 83 1 0 0 0 94540407004424 94540407416832 "
                       "94540886753280 140728222964338 140728222964377 140728222964377 140728222965731 0";
    /* nombre con espacios y paréntesis, SCHED_OTHER (0) */
    const char *other = "4820 (Web Content (x)) R 1 4820 4820 0 -1 4194560 0 0 0 0 10 5 0 0 20 0 1 0 99 1 1 "
                        "18446744073709551615 1 1 1 0 0 0 0 0 0 0 0 0 17 3 0 0 0 0 0 0 0 0 0 0 0 0 0";

    TEST_ASSERT_EQ_INT(1, atlas_rt_stat_is_rt(fifo, &prio));
    TEST_ASSERT_EQ_INT(83, prio);
    TEST_ASSERT_EQ_INT(0, atlas_rt_stat_is_rt(other, &prio));
    TEST_ASSERT_EQ_INT(0, prio);
    TEST_ASSERT_EQ_INT(-1, atlas_rt_stat_is_rt("1 (corto) S 1 2", &prio));
    TEST_ASSERT_EQ_INT(-1, atlas_rt_stat_is_rt(NULL, &prio));
    /* el propio proceso de la prueba: normal, y se puede mirar */
    TEST_ASSERT(atlas_rt_process_is_rt(getpid(), &prio) == 0 || atlas_rt_process_is_rt(getpid(), &prio) == 1);
    TEST_ASSERT_EQ_INT(-1, atlas_rt_process_is_rt(0, &prio));
}

static void test_conf(void)
{
    const char *viejo = "context.modules = [\n  { name = libpipewire-module-protocol-native }\n"
                        "  { name = libpipewire-module-client-node }\n]\n";
    const char *comentado = "context.modules = [\n#  { name = libpipewire-module-rt }\n]\n";
    const char *bueno = "context.modules = [\n  { name = libpipewire-module-rt\n    args = { nice.level = -11 } }\n]\n";

    TEST_ASSERT_EQ_INT(1, atlas_rt_conf_lacks_rt(viejo));
    TEST_ASSERT_EQ_INT(1, atlas_rt_conf_lacks_rt(comentado));
    TEST_ASSERT_EQ_INT(0, atlas_rt_conf_lacks_rt(bueno));
    TEST_ASSERT_EQ_INT(0, atlas_rt_conf_lacks_rt(NULL));   /* sin archivo: nada que avisar */
}

static void test_mic_preset(void)
{
    char d[400], f[200];
    const char *antes =
        "{\"input\":{\"plugins_order\":[\"gate#0\",\"deepfilternet#0\",\"compressor#0\"],"
        "\"gate#0\":{\"curve-threshold\":-50.0,\"reduction\":-12.0},"
        "\"deepfilternet#0\":{\"attenuation-limit\":60.0}}}";
    const char *ahora =
        "{\"input\":{\"plugins_order\":[\"gate#0\",\"deepfilternet#0\"],"
        "\"gate#0\":{\"curve-threshold\":-60.0,\"reduction\":-6.0},"
        "\"deepfilternet#0\":{\"attenuation-limit\":20.0}}}";
    /* el plugin está en el preset pero no en la cadena: no cuenta */
    const char *fuera = "{\"input\":{\"plugins_order\":[\"compressor#0\"],"
                        "\"deepfilternet#0\":{\"attenuation-limit\":100.0}}}";
    /* DeepFilterNet sin límite escrito: el de EasyEffects es 100 dB */
    const char *por_defecto = "{\"input\":{\"plugins_order\":[\"deepfilternet#0\"],\"deepfilternet#0\":{}}}";

    TEST_ASSERT_EQ_INT(2, atlas_rt_mic_preset_check(antes, d, sizeof(d), f, sizeof(f)));
    TEST_ASSERT(strstr(d, "60 dB") != NULL);
    TEST_ASSERT(strstr(f, "20 dB") != NULL);
    TEST_ASSERT_EQ_INT(0, atlas_rt_mic_preset_check(ahora, d, sizeof(d), f, sizeof(f)));
    TEST_ASSERT_EQ_STR("", d);
    TEST_ASSERT_EQ_INT(0, atlas_rt_mic_preset_check(fuera, d, sizeof(d), f, sizeof(f)));
    TEST_ASSERT_EQ_INT(1, atlas_rt_mic_preset_check(por_defecto, d, sizeof(d), f, sizeof(f)));
    TEST_ASSERT_EQ_INT(-1, atlas_rt_mic_preset_check("roto", d, sizeof(d), f, sizeof(f)));
    TEST_ASSERT_EQ_INT(-1, atlas_rt_mic_preset_check("{\"output\":{}}", d, sizeof(d), f, sizeof(f)));
    TEST_ASSERT_EQ_INT(-1, atlas_rt_mic_preset_check(NULL, d, sizeof(d), f, sizeof(f)));
}

static void test_underruns(void)
{
    TEST_ASSERT(!atlas_rt_dfn_underruns_bad(2));    /* tras reiniciar EasyEffects el 22-12 */
    TEST_ASSERT(atlas_rt_dfn_underruns_bad(13));    /* la semana anterior al arreglo */
}

int main(void)
{
    test_stat();
    test_conf();
    test_mic_preset();
    test_underruns();
    return test_summary();
}
