/*
 * Pruebas del detector de «chip mudo» (atlas_silence).
 * Los textos de /proc son los de la Sound Blaster Z real (13-12-2026).
 */
#include "test_fixture.h"
#include "test_common.h"

#include "atlas.h"
#include "atlas_silence.h"

static const char *WUH_INFO =
    "card: 1\ndevice: 2\nsubdevice: 0\nstream: CAPTURE\nid: CA0132 What U Hear\n"
    "name: CA0132 What U Hear\nsubname: subdevice #0\nclass: 0\nsubclass: 0\n";
static const char *ANALOG_INFO =
    "card: 1\ndevice: 0\nsubdevice: 0\nstream: CAPTURE\nid: CA0132 Analog\n"
    "name: CA0132 Analog\nsubname: subdevice #0\n";

static void test_level_stats(void)
{
    short silence[64] = { 0 };
    short music[6] = { 0, 120, -3000, 0, 32767, -32768 };
    AtlasLevelStats a, b;

    atlas_level_stats(silence, 64, &a);
    TEST_ASSERT_EQ_INT(64, (int)a.samples);
    TEST_ASSERT_EQ_INT(0, (int)a.nonzero);
    TEST_ASSERT_EQ_INT(0, a.peak);

    atlas_level_stats(music, 6, &b);
    TEST_ASSERT_EQ_INT(4, (int)b.nonzero);
    TEST_ASSERT_EQ_INT(32768, b.peak);   /* -32768 no desborda */

    atlas_level_merge(&a, &b);
    TEST_ASSERT_EQ_INT(70, (int)a.samples);
    TEST_ASSERT_EQ_INT(4, (int)a.nonzero);
    TEST_ASSERT_EQ_INT(32768, a.peak);

    atlas_level_stats(NULL, 0, &a);
    TEST_ASSERT_EQ_INT(0, (int)a.samples);
}

static void test_dbfs(void)
{
    TEST_ASSERT(atlas_level_dbfs(0) == ATLAS_DBFS_FLOOR);
    TEST_ASSERT(atlas_level_dbfs(32768) > -0.01 && atlas_level_dbfs(32768) < 0.01);
    TEST_ASSERT(atlas_level_dbfs(16384) > -6.1 && atlas_level_dbfs(16384) < -5.9);
}

static void test_loopback_info(void)
{
    TEST_ASSERT_EQ_INT(1, atlas_loopback_info_matches(WUH_INFO));
    TEST_ASSERT_EQ_INT(0, atlas_loopback_info_matches(ANALOG_INFO));
    TEST_ASSERT_EQ_INT(0, atlas_loopback_info_matches(NULL));
    /* la mención fuera de id/name no cuenta */
    TEST_ASSERT_EQ_INT(0, atlas_loopback_info_matches("subname: What U Hear\n"));
}

static void test_pci_address(void)
{
    TEST_ASSERT_EQ_INT(1, atlas_pci_address_valid("0000:27:00.0"));
    TEST_ASSERT_EQ_INT(1, atlas_pci_address_valid("0000:2b:00.7"));
    TEST_ASSERT_EQ_INT(0, atlas_pci_address_valid("0000:27:00.8"));   /* función > 7 */
    TEST_ASSERT_EQ_INT(0, atlas_pci_address_valid("0000:2B:00.0"));   /* mayúsculas */
    TEST_ASSERT_EQ_INT(0, atlas_pci_address_valid("0000:27:00.0;rm"));
    TEST_ASSERT_EQ_INT(0, atlas_pci_address_valid("../../27:00.0"));
    TEST_ASSERT_EQ_INT(0, atlas_pci_address_valid(""));
    TEST_ASSERT_EQ_INT(0, atlas_pci_address_valid(NULL));
}

static void test_verdict(void)
{
    AtlasLevelStats zero = { 1000, 0, 0 }, sound = { 1000, 900, 5000 };

    /* lo que suena ya demuestra que hay salida */
    TEST_ASSERT_EQ_INT(ATLAS_OUT_SOUND, atlas_output_verdict(&sound, 0, NULL));
    /* el caso del 13-12: silencio y ni el tono sale → chip mudo */
    TEST_ASSERT_EQ_INT(ATLAS_OUT_MUTE_CHIP, atlas_output_verdict(&zero, 1, &zero));
    /* silencio pero el tono sí sale → todo bien (no sonaba nada) */
    TEST_ASSERT_EQ_INT(ATLAS_OUT_SOUND, atlas_output_verdict(&zero, 1, &sound));
    /* silencio sin tono: no se puede concluir */
    TEST_ASSERT_EQ_INT(ATLAS_OUT_QUIET, atlas_output_verdict(&zero, 0, NULL));
    TEST_ASSERT_EQ_STR("mute_chip", atlas_output_verdict_name(ATLAS_OUT_MUTE_CHIP));
}

static void test_inaudible(void)
{
    AtlasNode n = { .volume = { .channels = 6 } };
    int i;

    for (i = 0; i < 6; i++)
        n.volume.value[i] = 655;          /* 1 %: el caso del 27-12 */
    TEST_ASSERT_EQ_INT(1, atlas_volume_inaudible(&n));
    n.volume.value[2] = 65536;            /* un canal que se oye basta */
    TEST_ASSERT_EQ_INT(0, atlas_volume_inaudible(&n));
    n.mute = 1;
    TEST_ASSERT_EQ_INT(1, atlas_volume_inaudible(&n));
    n.mute = 0;
    n.volume.channels = 0;                /* sin datos de volumen no se avisa */
    TEST_ASSERT_EQ_INT(0, atlas_volume_inaudible(&n));
}

/* El número de tarjeta cambia (hoy la NVIDIA quedó como 0): todo se busca. */
static void test_sysfs_lookup(void)
{
    char pci[32];

    fx_setup();
    setenv("ATLAS_PROC_ROOT", fx_root, 1);
    setenv("ATLAS_SYS_ROOT", fx_root, 1);
    fx_write("asound/card1/pcm0c/info", ANALOG_INFO);
    fx_write("asound/card1/pcm2c/info", WUH_INFO);
    fx_mkdirs("devices/pci0000:00/0000:00:01.3/0000:27:00.0");
    fx_symlink("../../../devices/pci0000:00/0000:00:01.3/0000:27:00.0", "class/sound/card1/device");
    fx_symlink("../../../devices/weird/not-a-pci", "class/sound/card3/device");

    TEST_ASSERT_EQ_INT(2, atlas_loopback_device(1));
    TEST_ASSERT_EQ_INT(-1, atlas_loopback_device(0));
    TEST_ASSERT_EQ_INT(0, atlas_card_pci_address(1, pci, sizeof(pci)));
    TEST_ASSERT_EQ_STR("0000:27:00.0", pci);
    TEST_ASSERT_EQ_INT(-1, atlas_card_pci_address(3, pci, sizeof(pci)));
    TEST_ASSERT_EQ_STR("", pci);
    TEST_ASSERT_EQ_INT(-1, atlas_card_pci_address(7, pci, sizeof(pci)));

    unsetenv("ATLAS_PROC_ROOT");
    unsetenv("ATLAS_SYS_ROOT");
    fx_teardown();
}

int main(void)
{
    test_level_stats();
    test_dbfs();
    test_loopback_info();
    test_pci_address();
    test_verdict();
    test_inaudible();
    test_sysfs_lookup();
    return test_summary();
}
