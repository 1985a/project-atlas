/*
 * Altavoces y auriculares por puertos (la tarjeta integrada de un portátil).
 * Un pactl simulado guarda en archivos el puerto activo y si hay algo enchufado.
 */
#include "test_fixture.h"
#include "test_common.h"

#include <sys/socket.h>
#include <sys/un.h>

#include "atlas.h"
#include "atlas_audio.h"
#include "atlas_deps.h"
#include "atlas_output.h"

static const char *PACTL =
    "#!/bin/sh\n"
    "d=${0%/bin/pactl}; port=$(/bin/cat $d/port); plug=$(/bin/cat $d/plug); def=$(/bin/cat $d/default)\n"
    "case \"$*\" in\n"
    "*' info') echo \"{\\\"server_name\\\":\\\"x\\\",\\\"default_sink_name\\\":\\\"$def\\\"}\";;\n"
    "*'list cards') [ $plug = available ] && spk='not available' || spk='availability unknown'\n"
    " /bin/sed \"s/@PLUG@/$plug/;s/@SPK@/$spk/\" $d/cards.json;;\n"
    "*'list sinks') /bin/sed \"s/@PORT@/$port/\" $d/sinks.json;;\n"
    "set-sink-port*) echo $3 > $d/port; echo \"$*\" >> $d/log;;\n"
    "*list*) echo '[]';;\n"
    "esac\n";

static const char *CARDS =
    "[{\"name\":\"alsa_card.pci-0000_00_1f.3\",\"active_profile\":\"output:analog-stereo+input:analog-stereo\","
    "\"properties\":{\"device.description\":\"Built-in Audio\",\"alsa.card\":\"0\"},"
    "\"profiles\":{\"off\":{\"sinks\":0,\"sources\":0,\"available\":true},"
    "\"output:analog-stereo\":{\"sinks\":1,\"sources\":0,\"available\":true},"
    "\"output:analog-stereo+input:analog-stereo\":{\"sinks\":1,\"sources\":1,\"available\":true}},"
    "\"ports\":{\"analog-input-headset-mic\":{\"type\":\"Headset\",\"availability\":\"available\",\"profiles\":[]},"
    "\"analog-output-speaker\":{\"type\":\"Speaker\",\"availability\":\"@SPK@\","
    "\"profiles\":[\"output:analog-stereo\",\"output:analog-stereo+input:analog-stereo\"]},"
    "\"analog-output-headphones\":{\"type\":\"Headphones\",\"availability\":\"@PLUG@\","
    "\"profiles\":[\"output:analog-stereo\",\"output:analog-stereo+input:analog-stereo\"]}}}]";

#define SINK "alsa_output.pci-0000_00_1f.3.analog-stereo"
static const char *SINKS =
    "[{\"name\":\"" SINK "\",\"active_port\":\"@PORT@\",\"properties\":{\"device.api\":\"alsa\",\"alsa.card\":\"0\"}},"
    "{\"name\":\"easyeffects_sink\",\"properties\":{}},"
    "{\"name\":\"bluez_output.X\",\"properties\":{\"device.api\":\"bluez5\"}}]";

static char self_exe[600];

static void chmod_bin(const char *name)
{
    char path[512];
    snprintf(path, sizeof(path), "%s/bin/%s", fx_root, name);
    chmod(path, 0755);
}

static void answer(int code)
{
    char text[128];
    snprintf(text, sizeof(text), "#!/bin/sh\n[ \"$1\" = --ask-output ] && echo x >> ${0%%/bin/*}/asked; exit %d\n", code);
    fx_write("bin/atlas-audio", text);
    chmod_bin("atlas-audio");
}

static int port_is(const char *want)
{
    char path[512], *t;
    int r;
    snprintf(path, sizeof(path), "%s/port", fx_root);
    t = atlas_read_file(path, 256);
    r = t && !strncmp(t, want, strlen(want));
    free(t);
    return r;
}

static int asked(void)
{
    char path[512], *t;
    int n;
    snprintf(path, sizeof(path), "%s/asked", fx_root);
    t = atlas_read_file(path, 256);
    n = t ? (int)strlen(t) / 2 : 0;
    free(t);
    return n;
}

/* deja que la ventana simulada termine y llegue la respuesta */
static void wait_answer(void)
{
    int i;
    for (i = 0; i < 100; i++) {
        while (g_main_context_iteration(NULL, FALSE))
            ;
        atlas_msleep(5);
    }
}

/* lo que hace WirePlumber al enchufar o desenchufar */
static void plug(int on)
{
    fx_write("plug", on ? "available" : "not available");
    fx_write("port", on ? "analog-output-headphones" : "analog-output-speaker");
}

static void test_find(void)
{
    AtlasAudio *a = malloc(sizeof(*a));
    AtlasPortOutput o;

    plug(0);
    fx_write("default", SINK);
    TEST_ASSERT_EQ_INT(0, atlas_audio_query_outputs(a));
    TEST_ASSERT_EQ_INT(1, atlas_output_ports_find(a, &o));
    TEST_ASSERT_EQ_INT(0, o.card);
    TEST_ASSERT_EQ_STR("analog-output-headphones", o.hp_port);
    TEST_ASSERT_EQ_STR("analog-output-speaker", o.spk_port);
    TEST_ASSERT_EQ_INT(0, o.plugged);
    TEST_ASSERT_EQ_INT(ATLAS_OUT_SPEAKERS, o.active);

    /* salida virtual (EasyEffects) por defecto: vale la tarjeta que hay debajo */
    fx_write("default", "easyeffects_sink");
    atlas_audio_query_outputs(a);
    TEST_ASSERT_EQ_INT(1, atlas_output_ports_find(a, &o));
    /* con Bluetooth, el jack no pinta nada */
    fx_write("default", "bluez_output.X");
    atlas_audio_query_outputs(a);
    TEST_ASSERT_EQ_INT(0, atlas_output_ports_find(a, &o));
    fx_write("default", SINK);
    free(a);
}

static void test_plug_and_ask(void)
{
    atlas_output_tick(self_exe);               /* referencia: no pregunta */
    TEST_ASSERT_EQ_INT(0, asked());

    /* «seguir por los altavoces» con los auriculares puestos */
    answer(10);
    plug(1);
    atlas_output_tick(self_exe);
    wait_answer();
    TEST_ASSERT_EQ_INT(1, asked());
    TEST_ASSERT(port_is("analog-output-speaker"));
    TEST_ASSERT_EQ_INT(ATLAS_OUT_SPEAKERS, atlas_output_mode());
    atlas_output_tick(self_exe);               /* sin cambios en el jack: no insiste */
    wait_answer();
    TEST_ASSERT_EQ_INT(1, asked());
    TEST_ASSERT(port_is("analog-output-speaker"));

    plug(0);
    atlas_output_tick(self_exe);
    TEST_ASSERT_EQ_INT(ATLAS_OUT_SPEAKERS, atlas_output_mode());

    /* auriculares, o nadie contesta */
    answer(0);
    plug(1);
    atlas_output_tick(self_exe);
    wait_answer();
    TEST_ASSERT_EQ_INT(2, asked());
    TEST_ASSERT(port_is("analog-output-headphones"));
    TEST_ASSERT_EQ_INT(ATLAS_OUT_HEADPHONES, atlas_output_mode());

    /* al desenchufar, siempre a los altavoces */
    plug(0);
    atlas_output_tick(self_exe);
    TEST_ASSERT_EQ_INT(2, asked());
    TEST_ASSERT_EQ_INT(ATLAS_OUT_SPEAKERS, atlas_output_mode());
}

static void test_without_question(void)
{
    /* la ventana no se puede abrir: auriculares */
    answer(1);
    plug(1);
    atlas_output_tick(self_exe);
    wait_answer();
    TEST_ASSERT_EQ_INT(ATLAS_OUT_HEADPHONES, atlas_output_mode());
    plug(0);
    atlas_output_tick(self_exe);

    atlas_conf_set("output.ask", "no");
    answer(10);
    plug(1);
    atlas_output_tick(self_exe);
    wait_answer();
    TEST_ASSERT_EQ_INT(3, asked());
    TEST_ASSERT_EQ_INT(ATLAS_OUT_HEADPHONES, atlas_output_mode());
    atlas_conf_set("output.ask", "yes");
}

static void test_manual_and_foreign_change(void)
{
    TEST_ASSERT_EQ_INT(0, atlas_output_set(ATLAS_OUT_SPEAKERS, "manual"));
    TEST_ASSERT(port_is("analog-output-speaker"));
    /* otro programa cambia el puerto: Atlas lo sigue sin preguntar */
    fx_write("port", "analog-output-headphones");
    atlas_output_tick(self_exe);
    TEST_ASSERT_EQ_INT(ATLAS_OUT_HEADPHONES, atlas_output_mode());
    TEST_ASSERT_EQ_INT(3, asked());
}

/* al enchufar, la salida desaparece un instante: la pregunta no se pierde */
static void test_sink_blinks(void)
{
    int before = asked();

    plug(0);
    atlas_output_tick(self_exe);
    answer(10);
    plug(1);
    fx_write("sinks.json", "[]");
    atlas_output_tick(self_exe);
    TEST_ASSERT_EQ_INT(before, asked());
    fx_write("sinks.json", SINKS);
    atlas_output_tick(self_exe);
    wait_answer();
    TEST_ASSERT_EQ_INT(before + 1, asked());
    TEST_ASSERT(port_is("analog-output-speaker"));
}

/* el servicio arrancó sin pantalla en el entorno: la encuentra por su socket */
static void test_display(void)
{
    struct sockaddr_un sa = { .sun_family = AF_UNIX };
    int dead = socket(AF_UNIX, SOCK_STREAM, 0), live = socket(AF_UNIX, SOCK_STREAM, 0);

    unsetenv("DISPLAY");
    unsetenv("WAYLAND_DISPLAY");
    snprintf(sa.sun_path, sizeof(sa.sun_path), "%s/wayland-0", fx_root);
    TEST_ASSERT_EQ_INT(0, bind(dead, (struct sockaddr *)&sa, sizeof(sa)));
    close(dead);   /* de una sesión anterior: nadie contesta */
    snprintf(sa.sun_path, sizeof(sa.sun_path), "%s/wayland-3", fx_root);
    TEST_ASSERT_EQ_INT(0, bind(live, (struct sockaddr *)&sa, sizeof(sa)));
    TEST_ASSERT_EQ_INT(0, listen(live, 4));
    TEST_ASSERT_EQ_INT(ATLAS_DISPLAY_FOUND, atlas_display_ensure());
    TEST_ASSERT_EQ_STR("wayland-3", getenv("WAYLAND_DISPLAY"));
    TEST_ASSERT_EQ_INT(ATLAS_DISPLAY_KNOWN, atlas_display_ensure());
    close(live);
}

static void test_owned_controls(void)
{
    TEST_ASSERT_EQ_INT(1, atlas_output_port_control(0, "Headphone Playback Switch"));
    TEST_ASSERT_EQ_INT(1, atlas_output_port_control(0, "Auto-Mute Mode"));
    TEST_ASSERT_EQ_INT(0, atlas_output_port_control(0, "Master Playback Volume"));
    TEST_ASSERT_EQ_INT(0, atlas_output_port_control(1, "Headphone Playback Switch"));
}

int main(void)
{
    char path[600], *real_path = strdup(getenv("PATH"));

    fx_setup();
    fx_write("bin/pactl", PACTL);
    chmod_bin("pactl");
    fx_write("cards.json", CARDS);
    fx_write("sinks.json", SINKS);
    snprintf(path, sizeof(path), "%s/bin", fx_root);
    setenv("PATH", path, 1);
    snprintf(self_exe, sizeof(self_exe), "%s/audio-profile", path);
    setenv("ATLAS_SYS_ROOT", fx_root, 1);    /* sin la tarjeta real de esta máquina */
    setenv("ATLAS_PROC_ROOT", fx_root, 1);
    setenv("ATLAS_CONFIG_DIR", fx_root, 1);
    setenv("ATLAS_STATE_DIR", fx_root, 1);
    setenv("ATLAS_CACHE_DIR", fx_root, 1);
    setenv("XDG_RUNTIME_DIR", fx_root, 1);
    setenv("HOME", fx_root, 1);
    atlas_json_mode = 1;

    test_find();
    test_plug_and_ask();
    test_without_question();
    test_manual_and_foreign_change();
    test_sink_blinks();
    test_display();
    test_owned_controls();
    setenv("PATH", real_path, 1);   /* fx_teardown usa rm */
    free(real_path);
    fx_teardown();
    return test_summary();
}
