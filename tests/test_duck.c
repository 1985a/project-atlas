/*
 * Bajar la música con un juego abierto, de punta a punta: pactl simulado con
 * MPD y RetroArch, sin efectos en la tarjeta ni EasyEffects.
 */
#include "test_fixture.h"
#include "test_common.h"

#include "atlas.h"
#include "atlas_auto.h"

static const char *PACTL =
    "#!/bin/sh\n"
    "d=${0%/bin/pactl}\n"
    "case \"$*\" in\n"
    "*'list sink-inputs') /bin/sed \"s/@VOL@/$(/bin/cat $d/vol)/\" $d/inputs.json;;\n"
    "set-sink-input-volume*) [ $2 = 7 ] && echo ${3%\\%} > $d/vol; [ $2 = 7 ] || echo $2 >> $d/others;;\n"
    "*) echo '[]';;\n"
    "esac\n";

#define STREAM(i, bin, vol) \
    "{\"index\":" i ",\"corked\":false,\"volume\":{\"front-left\":{\"value_percent\":\"" vol "%\"}}," \
    "\"properties\":{\"application.process.binary\":\"" bin "\",\"application.process.id\":\"999999999\"}}"

static int volume(void)
{
    char path[512], *t;
    int v;
    snprintf(path, sizeof(path), "%s/vol", fx_root);
    t = atlas_read_file(path, 64);
    v = t ? atoi(t) : -1;
    free(t);
    return v;
}

static void tick_and_fade(void)
{
    int i;
    atlas_auto_tick();
    for (i = 0; i < 100 && atlas_duck_fading(); i++) {
        atlas_msleep(ATLAS_DUCK_FADE_STEP_MS);
        atlas_duck_fade_step();
    }
}

static void open_game(int on)
{
    fx_write("inputs.json", on ? "[" STREAM("7", "mpd", "@VOL@") "," STREAM("8", "retroarch", "100") "]"
                               : "[" STREAM("7", "mpd", "@VOL@") "]");
}

int main(void)
{
    char path[600], repo[512], *real_path = strdup(getenv("PATH"));

    /* las reglas y perfiles de fábrica: desde la raíz o desde tests/ */
    if (!realpath(access("rules/auto.rules", F_OK) == 0 ? "." : "..", repo))
        return 2;
    fx_setup();
    fx_write("bin/pactl", PACTL);
    snprintf(path, sizeof(path), "%s/bin/pactl", fx_root);
    chmod(path, 0755);
    snprintf(path, sizeof(path), "%s/bin", fx_root);
    setenv("PATH", path, 1);
    setenv("ATLAS_DATA_DIR", repo, 1);
    setenv("ATLAS_CONFIG_DIR", fx_root, 1);
    setenv("ATLAS_STATE_DIR", fx_root, 1);
    setenv("XDG_RUNTIME_DIR", fx_root, 1);
    setenv("HOME", fx_root, 1);
    unsetenv("DBUS_SESSION_BUS_ADDRESS");
    unsetenv("SWAYSOCK");
    fx_write("auto.json", "{\"enabled\": false}");   /* solo volúmenes: sin cambiar de perfil */
    fx_write("vol", "100");

    open_game(0);
    tick_and_fade();
    TEST_ASSERT_EQ_INT(100, volume());
    open_game(1);
    tick_and_fade();
    TEST_ASSERT_EQ_INT(atlas_duck_volume(100, 30), volume());   /* viene encendido, al 30 % */
    tick_and_fade();
    TEST_ASSERT_EQ_INT(atlas_duck_volume(100, 30), volume());   /* no sigue bajando */
    open_game(0);
    tick_and_fade();
    TEST_ASSERT_EQ_INT(100, volume());

    atlas_conf_set("duck.with_games", "no");
    open_game(1);
    tick_and_fade();
    TEST_ASSERT_EQ_INT(100, volume());
    atlas_conf_set("duck.with_games", "yes");

    /* si lo subes a mano mientras juegas, se respeta */
    tick_and_fade();
    fx_write("vol", "90");
    tick_and_fade();
    tick_and_fade();
    TEST_ASSERT_EQ_INT(90, volume());

    snprintf(path, sizeof(path), "%s/others", fx_root);
    TEST_ASSERT(!atlas_file_exists(path));                      /* el juego no se toca */

    setenv("PATH", real_path, 1);
    free(real_path);
    fx_teardown();
    return test_summary();
}
