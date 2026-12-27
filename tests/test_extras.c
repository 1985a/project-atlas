/* Extras: configuración de EasyEffects, listas, noche, bajar la música,
 * señales del asistente de altavoces e importación segura. */
#include "test_fixture.h"
#include <math.h>

#include "test_common.h"

#include "atlas.h"
#include "atlas_auto.h"
#include "atlas_deps.h"
#include "atlas_ee.h"
#include "atlas_eq.h"
#include "atlas_speakers.h"
#include "atlas_transfer.h"

static void test_ini(void)
{
    const char *rc = "[Presets]\nlastLoadedOutputPreset=Musica\n\n[StreamOutputs]\noutputDevice=alsa_card\nplugins=eq#0\n\n[Style]\nx=1\n";
    char v[128], *s, *t;

    TEST_ASSERT_EQ(atlas_ini_get(rc, "StreamOutputs", "outputDevice", v, sizeof(v)), 0);
    TEST_ASSERT_EQ_STR("alsa_card", v);
    /* una clave con el mismo nombre en otro grupo no cuenta */
    TEST_ASSERT_EQ(atlas_ini_get(rc, "Style", "outputDevice", v, sizeof(v)), -1);
    TEST_ASSERT_EQ(atlas_ini_get(rc, "StreamOutputs", "output", v, sizeof(v)), -1);

    /* sustituir */
    s = atlas_ini_set(rc, "StreamOutputs", "outputDevice", "atlas_upmix");
    TEST_ASSERT_EQ(atlas_ini_get(s, "StreamOutputs", "outputDevice", v, sizeof(v)), 0);
    TEST_ASSERT_EQ_STR("atlas_upmix", v);
    TEST_ASSERT(strstr(s, "[Style]\nx=1\n") != NULL);
    TEST_ASSERT(strstr(s, "plugins=eq#0") != NULL);
    /* clave nueva en un grupo que existe: dentro del grupo, antes del siguiente */
    t = atlas_ini_set(s, "StreamOutputs", "blocklist", "mpv,vlc");
    TEST_ASSERT(strstr(t, "plugins=eq#0\nblocklist=mpv,vlc\n\n[Style]") != NULL);
    g_free(s);
    /* grupo nuevo al final */
    s = atlas_ini_set(t, "Nuevo", "k", "v");
    TEST_ASSERT(strstr(s, "x=1\n\n[Nuevo]\nk=v\n") != NULL);
    g_free(s);
    g_free(t);
    /* archivo vacío o inexistente */
    s = atlas_ini_set(NULL, "StreamOutputs", "blocklist", "mpv");
    TEST_ASSERT_EQ_STR("[StreamOutputs]\nblocklist=mpv\n", s);
    g_free(s);
    /* el último grupo sin salto de línea final */
    s = atlas_ini_set("[A]\nk=1", "A", "j", "2");
    TEST_ASSERT_EQ_STR("[A]\nk=1\nj=2\n", s);
    g_free(s);
}

static void test_lists(void)
{
    char l[64] = "";

    TEST_ASSERT_EQ(atlas_list_add(l, sizeof(l), "mpv"), 1);
    TEST_ASSERT_EQ(atlas_list_add(l, sizeof(l), "vlc"), 1);
    TEST_ASSERT_EQ(atlas_list_add(l, sizeof(l), "mpv"), 0);       /* ya está */
    TEST_ASSERT_EQ(atlas_list_add(l, sizeof(l), "a,b"), 0);       /* comas no */
    TEST_ASSERT_EQ_STR("mpv,vlc", l);
    TEST_ASSERT(atlas_list_has(l, "vlc"));
    TEST_ASSERT(!atlas_list_has(l, "vl"));                        /* entero, no prefijo */
    TEST_ASSERT_EQ(atlas_list_remove(l, sizeof(l), "mpv"), 1);
    TEST_ASSERT_EQ_STR("vlc", l);
    TEST_ASSERT_EQ(atlas_list_remove(l, sizeof(l), "kodi"), 0);
    TEST_ASSERT_EQ(atlas_list_remove(l, sizeof(l), "vlc"), 1);
    TEST_ASSERT_EQ_STR("", l);
}

static void test_night(void)
{
    TEST_ASSERT_EQ_INT(23 * 60, atlas_hhmm_parse("23:00"));
    TEST_ASSERT_EQ_INT(7 * 60 + 5, atlas_hhmm_parse("07:05"));
    TEST_ASSERT_EQ_INT(-1, atlas_hhmm_parse("24:00"));
    TEST_ASSERT_EQ_INT(-1, atlas_hhmm_parse("7"));
    TEST_ASSERT_EQ_INT(-1, atlas_hhmm_parse("07:00x"));
    /* cruza la medianoche */
    TEST_ASSERT(atlas_night_window(23 * 60 + 30, 23 * 60, 7 * 60));
    TEST_ASSERT(atlas_night_window(3 * 60, 23 * 60, 7 * 60));
    TEST_ASSERT(!atlas_night_window(7 * 60, 23 * 60, 7 * 60));      /* el final no entra */
    TEST_ASSERT(!atlas_night_window(12 * 60, 23 * 60, 7 * 60));
    /* dentro del mismo día */
    TEST_ASSERT(atlas_night_window(14 * 60, 13 * 60, 15 * 60));
    TEST_ASSERT(!atlas_night_window(16 * 60, 13 * 60, 15 * 60));
    TEST_ASSERT(!atlas_night_window(5, 60, 60));                     /* vacío */
    /* los juegos se quedan con su perfil */
    TEST_ASSERT(atlas_night_replaces("music"));
    TEST_ASSERT(atlas_night_replaces("video"));
    TEST_ASSERT(!atlas_night_replaces("fps"));
    TEST_ASSERT(!atlas_night_replaces("retro"));
    TEST_ASSERT(!atlas_night_replaces("night"));
    TEST_ASSERT(!atlas_night_replaces(""));
}

static void test_deps_missing(void)
{
    const AtlasDep *missing[16];
    char path[512], *real_path = strdup(getenv("PATH"));
    int n, i, plugins = 0;

    fx_setup();
    fx_path(path, sizeof(path), "bin");
    setenv("PATH", path, 1);
    setenv("ATLAS_LV2_DIR", path, 1);
    n = atlas_deps_missing(missing, 16);
    TEST_ASSERT(n >= 5);
    TEST_ASSERT_EQ_STR("easyeffects", missing[0]->package);
    /* con el plugin puesto (una carpeta con su manifiesto) deja de faltar */
    fx_write("bin/lsp-plugins.lv2/manifest.ttl", "");
    TEST_ASSERT_EQ_INT(n - 1, atlas_deps_missing(missing, 16));
    for (i = 0; i < n - 1; i++)
        plugins += !strcmp(missing[i]->package, "lsp-plugins-lv2");
    TEST_ASSERT_EQ_INT(0, plugins);
    setenv("PATH", real_path, 1);
    unsetenv("ATLAS_LV2_DIR");
    fx_teardown();
    free(real_path);
}

static void test_ee_action(void)
{
    TEST_ASSERT_EQ_INT(ATLAS_EE_OPEN, atlas_ee_action(ATLAS_EE_CLOSED, 0, 1));
    TEST_ASSERT_EQ_INT(ATLAS_EE_LEAVE, atlas_ee_action(ATLAS_EE_CLOSED, 1, 1));   /* está arrancando */
    TEST_ASSERT_EQ_INT(ATLAS_EE_LEAVE, atlas_ee_action(ATLAS_EE_CLOSED, 0, 0));   /* no hace falta */
    TEST_ASSERT_EQ_INT(ATLAS_EE_LEAVE, atlas_ee_action(ATLAS_EE_MISSING, 0, 1));
    TEST_ASSERT_EQ_INT(ATLAS_EE_LEAVE, atlas_ee_action(ATLAS_EE_RUNNING, 0, 1));
    TEST_ASSERT_EQ_INT(ATLAS_EE_REOPEN, atlas_ee_action(ATLAS_EE_STUCK, 0, 0));
}

static void test_duck(void)
{
    AtlasAutoStream mpd, yt, paused, call, game;
    const char *music = "mpd", *calls = "discord,zoom";

    memset(&mpd, 0, sizeof(mpd));
    snprintf(mpd.binary, sizeof(mpd.binary), "mpd");
    mpd.index = 42;
    yt = paused = call = game = mpd;
    snprintf(yt.binary, sizeof(yt.binary), "brave");
    snprintf(yt.mpris, sizeof(yt.mpris), "Un vídeo");
    paused = yt;
    paused.corked = 1;
    snprintf(call.binary, sizeof(call.binary), "Discord");
    snprintf(game.binary, sizeof(game.binary), "game.x86_64");

    TEST_ASSERT(atlas_duck_is_music(&mpd, music));
    TEST_ASSERT(!atlas_duck_is_voice(&mpd, music, calls));
    TEST_ASSERT(atlas_duck_is_voice(&yt, music, calls));
    TEST_ASSERT(!atlas_duck_is_voice(&paused, music, calls));       /* en pausa */
    TEST_ASSERT(atlas_duck_is_voice(&call, music, calls));          /* sin distinguir mayúsculas */
    TEST_ASSERT(!atlas_duck_is_voice(&game, music, calls));         /* un juego no baja la música */
    TEST_ASSERT(!atlas_duck_covers_music(&game, music, calls, 1));  /* ni juego ni vídeo */
    snprintf(game.profile, sizeof(game.profile), "retro");
    TEST_ASSERT(atlas_duck_covers_music(&game, music, calls, 1));
    TEST_ASSERT(!atlas_duck_covers_music(&game, music, calls, 0));
    TEST_ASSERT(atlas_duck_covers_music(&yt, music, calls, 0));
    game.corked = 1;
    TEST_ASSERT(!atlas_duck_covers_music(&game, music, calls, 1));  /* juego sin sonido */
    game.corked = 0;
    game.profile[0] = '\0';
    snprintf(game.role, sizeof(game.role), "phone");
    TEST_ASSERT(atlas_duck_is_voice(&game, music, calls));          /* el rol manda */
    /* MPD con salida PipeWire: sin programa, con nombre de aplicación */
    {
        AtlasAutoStream pw = mpd;
        pw.binary[0] = '\0';
        snprintf(pw.app, sizeof(pw.app), "Music Player Daemon");
        TEST_ASSERT(atlas_duck_is_music(&pw, "mpd, Music Player Daemon"));
        TEST_ASSERT(!atlas_duck_is_voice(&pw, "mpd, Music Player Daemon", calls));
    }
    /* juegos: bajan con una llamada, no con un vídeo */
    {
        AtlasAutoStream sm, br;
        memset(&sm, 0, sizeof(sm));
        snprintf(sm.app, sizeof(sm.app), "Super Metroid");
        snprintf(sm.role, sizeof(sm.role), "game");
        sm.index = 7;
        TEST_ASSERT(atlas_duck_is_game(&sm));
        TEST_ASSERT(atlas_duck_should_lower(&sm, music, 0, 1, 1));      /* llamada */
        TEST_ASSERT(!atlas_duck_should_lower(&sm, music, 1, 0, 1));     /* solo vídeo */
        TEST_ASSERT(!atlas_duck_should_lower(&sm, music, 1, 1, 0));     /* duck.games=no */
        sm.role[0] = '\0';
        TEST_ASSERT(!atlas_duck_is_game(&sm));
        snprintf(sm.profile, sizeof(sm.profile), "retro");               /* por la regla */
        TEST_ASSERT(atlas_duck_is_game(&sm));
        sm.corked = 1;
        TEST_ASSERT(!atlas_duck_is_game(&sm));
        TEST_ASSERT(atlas_duck_should_lower(&mpd, music, 1, 0, 0));     /* la música, con vídeo */
        TEST_ASSERT(!atlas_duck_should_lower(&mpd, music, 0, 0, 1));
        /* la voz de la llamada (Brave) nunca se baja */
        memset(&br, 0, sizeof(br));
        snprintf(br.binary, sizeof(br.binary), "brave");
        br.index = 9;
        TEST_ASSERT(!atlas_duck_should_lower(&br, music, 1, 1, 1));
        /* WhatsApp Web: el navegador graba del micrófono */
        TEST_ASSERT(atlas_duck_capture_is_call("brave", "brave,firefox", calls));
        TEST_ASSERT(atlas_duck_capture_is_call("Discord", "brave", calls));
        TEST_ASSERT(!atlas_duck_capture_is_call("easyeffects", "brave,firefox", calls));
        TEST_ASSERT(!atlas_duck_capture_is_call("", "brave", calls));
        TEST_ASSERT(atlas_duck_is_call(&call, music, calls));
        TEST_ASSERT(!atlas_duck_is_call(&yt, music, calls));            /* un vídeo no es llamada */
    }
    mpd.corked = 1;
    TEST_ASSERT(!atlas_duck_is_music(&mpd, music));
    /* 30 % de lo que se oye = 67 % en la escala cúbica de pactl (-10,5 dB), no casi silencio */
    TEST_ASSERT_EQ_INT(67, atlas_duck_volume(100, 30));
    TEST_ASSERT_EQ_INT(10, atlas_duck_volume(15, 30));   /* MPD al 15 %: sigue sonando */
    TEST_ASSERT_EQ_INT(46, atlas_duck_volume(100, 10));
    TEST_ASSERT_EQ_INT(1, atlas_duck_volume(1, 10));
    TEST_ASSERT_EQ_INT(80, atlas_duck_volume(80, 100));
    /* cambio suave: empieza y acaba donde toca, a mitad va por la mitad, sin saltos grandes */
    TEST_ASSERT_EQ_INT(67, atlas_duck_fade_value(67, 100, 0, 2500));
    TEST_ASSERT_EQ_INT(100, atlas_duck_fade_value(67, 100, 2500, 2500));
    TEST_ASSERT_EQ_INT(100, atlas_duck_fade_value(67, 100, 9999, 2500));
    TEST_ASSERT_EQ_INT(84, atlas_duck_fade_value(67, 100, 1250, 2500));
    TEST_ASSERT_EQ_INT(80, atlas_duck_fade_value(100, 80, 5, 0));
    {
        int t, prev = 67, maxjump = 0;
        for (t = 80; t <= 2500; t += 80) {
            int v = atlas_duck_fade_value(67, 100, t, 2500);
            TEST_ASSERT(v >= prev);
            if (v - prev > maxjump)
                maxjump = v - prev;
            prev = v;
        }
        TEST_ASSERT(maxjump <= 3);
    }
}

static void test_vad(void)
{
    AtlasVad v;
    short quiet[800], loud[800];
    long long t = 1000000;
    int i;

    memset(&v, 0, sizeof(v));
    for (i = 0; i < 800; i++) {
        quiet[i] = (short)(i % 2 ? 1 : -1);              /* ruido de confort de Meet, ~-90 dBFS */
        loud[i] = (short)(i % 16 < 8 ? 3000 : -3000);    /* una voz, ~-21 dBFS */
    }
    TEST_ASSERT(atlas_vad_dbfs(quiet, 800) < -80);
    TEST_ASSERT(atlas_vad_dbfs(loud, 800) > -25);
    TEST_ASSERT(atlas_vad_dbfs(NULL, 0) <= -120);
    /* nadie habla: la música no baja */
    for (i = 0; i < 50; i++)
        TEST_ASSERT_EQ_INT(0, atlas_vad_feed(&v, atlas_vad_dbfs(quiet, 800), t += 100));
    TEST_ASSERT_EQ_INT(0, v.voice);
    /* un golpe suelto (aviso de Meet, clic) no cuenta */
    atlas_vad_feed(&v, -20, t += 100);
    atlas_vad_feed(&v, -90, t += 100);
    TEST_ASSERT_EQ_INT(0, v.voice);
    /* alguien habla: a los 200 ms */
    TEST_ASSERT_EQ_INT(0, atlas_vad_feed(&v, -20, t += 100));
    TEST_ASSERT_EQ_INT(1, atlas_vad_feed(&v, -20, t += 100));
    /* pausa entre frases (3 s): sigue baja */
    for (i = 0; i < 30; i++)
        TEST_ASSERT_EQ_INT(0, atlas_vad_feed(&v, -90, t += 100));
    TEST_ASSERT_EQ_INT(1, v.voice);
    /* 4 s de silencio: vuelve */
    for (i = 0; i < 50 && v.voice; i++)
        atlas_vad_feed(&v, -90, t += 100);
    TEST_ASSERT_EQ_INT(0, v.voice);
    /* sin bloques (la llamada dejó de mandar sonido): caduca por tiempo */
    atlas_vad_feed(&v, -20, t += 100);
    atlas_vad_feed(&v, -20, t += 100);
    TEST_ASSERT_EQ_INT(1, v.voice);
    TEST_ASSERT_EQ_INT(0, atlas_vad_expire(&v, t + 1000));
    TEST_ASSERT_EQ_INT(1, atlas_vad_expire(&v, t + ATLAS_VAD_HOLD_MS + 1));
    TEST_ASSERT_EQ_INT(0, v.voice);
}

static double channel_rms(const short *buf, int frames, int ch)
{
    double s = 0.0;
    int i;
    for (i = 0; i < frames; i++) {
        double v = buf[(size_t)i * ATLAS_SPK_CHANNELS + ch] / 32767.0;
        s += v * v;
    }
    return sqrt(s / frames);
}

static void test_speakers(void)
{
    int frames = ATLAS_SPK_RATE, ch, other;
    short *buf = malloc(sizeof(short) * (size_t)frames * ATLAS_SPK_CHANNELS);
    double db;

    TEST_ASSERT_EQ_INT(0, atlas_spk_channel("fl"));
    TEST_ASSERT_EQ_INT(3, atlas_spk_channel("lfe"));
    TEST_ASSERT_EQ_INT(-1, atlas_spk_channel("sub"));
    TEST_ASSERT_EQ_STR("Center", atlas_spk_group_control("center"));
    TEST_ASSERT_NULL(atlas_spk_group_control("front"));
    TEST_ASSERT_EQ(atlas_spk_parse_db("  Mono: Playback 95 [96%] [5.00dB] [on]", &db), 0);
    TEST_ASSERT(fabs(db - 5.0) < 1e-9);
    TEST_ASSERT_EQ(atlas_spk_parse_db("Front Left: Playback 40 [40%] [-50.00dB]", &db), 0);
    TEST_ASSERT(fabs(db + 50.0) < 1e-9);
    TEST_ASSERT_EQ(atlas_spk_parse_db("[on]", &db), -1);

    /* ruido solo en su canal y al nivel pedido (las rampas restan un poco) */
    for (ch = 0; ch < ATLAS_SPK_CHANNELS; ch++) {
        atlas_spk_noise(buf, frames, ch, 500.0, 2000.0, -24.0, 7u);
        db = 20.0 * log10(channel_rms(buf, frames, ch));
        TEST_ASSERT(db > -25.0 && db < -23.5);
        for (other = 0; other < ATLAS_SPK_CHANNELS; other++)
            if (other != ch)
                TEST_ASSERT(channel_rms(buf, frames, other) == 0.0);
    }
    /* empieza y acaba en silencio (sin chasquidos) */
    TEST_ASSERT_EQ_INT(0, buf[3]);
    TEST_ASSERT(abs(buf[(size_t)(frames - 1) * ATLAS_SPK_CHANNELS + 5]) < 50);
    /* barrido: los dos frontales iguales, el resto callado */
    atlas_spk_sweep(buf, frames, 0x3u, 40.0, 250.0, -18.0);
    TEST_ASSERT(channel_rms(buf, frames, 0) > 0.05);
    TEST_ASSERT(fabs(channel_rms(buf, frames, 0) - channel_rms(buf, frames, 1)) < 1e-9);
    TEST_ASSERT(channel_rms(buf, frames, 2) == 0.0 && channel_rms(buf, frames, 3) == 0.0);
    free(buf);
}

static void test_transfer(void)
{
    const char *allowed[] = { ".config/audio-profile", ".local/share/easyeffects/output", NULL };

    TEST_ASSERT(atlas_transfer_member_ok(".config/audio-profile/", allowed));
    TEST_ASSERT(atlas_transfer_member_ok(".config/audio-profile/atlas.conf", allowed));
    TEST_ASSERT(atlas_transfer_member_ok("./.local/share/easyeffects/output/Musica.json", allowed));
    TEST_ASSERT(!atlas_transfer_member_ok(".config/audio-profile-x/a", allowed));   /* otro directorio */
    TEST_ASSERT(!atlas_transfer_member_ok(".config/audio-profile/../../.bashrc", allowed));
    TEST_ASSERT(!atlas_transfer_member_ok("../x", allowed));
    TEST_ASSERT(!atlas_transfer_member_ok("/etc/passwd", allowed));
    TEST_ASSERT(!atlas_transfer_member_ok(".bashrc", allowed));
    TEST_ASSERT(!atlas_transfer_member_ok("", allowed));
    /* «..» dentro de un nombre sí vale */
    TEST_ASSERT(atlas_transfer_member_ok(".config/audio-profile/a..b", allowed));
    /* solo archivos y carpetas: ni enlaces ni dispositivos */
    TEST_ASSERT(atlas_transfer_type_ok("-rw-r--r-- 1000/1000 5 2026-12-27 09:00 a"));
    TEST_ASSERT(atlas_transfer_type_ok("drwxr-xr-x 1000/1000 0 2026-12-27 09:00 d/"));
    TEST_ASSERT(!atlas_transfer_type_ok("lrwxrwxrwx 1000/1000 0 2026-12-27 09:00 d -> ../.."));
    TEST_ASSERT(!atlas_transfer_type_ok("hrw-r--r-- 1000/1000 0 2026-12-27 09:00 h link to .bashrc"));
    TEST_ASSERT(!atlas_transfer_type_ok("prw-r--r-- 1000/1000 0 2026-12-27 09:00 p"));
    TEST_ASSERT(!atlas_transfer_type_ok(""));
}

/* Un título con secuencias de terminal queda como texto inofensivo. */
static void test_clean_text(void)
{
    char esc[] = "a\033]0;x\007b", c1[] = "a\xc2\x9b" "31mb", ok[] = "Canción ñ → ♪";

    atlas_clean_text(esc);
    TEST_ASSERT_EQ_STR("a ]0;x b", esc);
    atlas_clean_text(c1);
    TEST_ASSERT_EQ_STR("a  31mb", c1);
    atlas_clean_text(ok);
    TEST_ASSERT_EQ_STR("Canción ñ → ♪", ok);
    atlas_clean_text(NULL);
}

int main(void)
{
    test_ini();
    test_lists();
    test_night();
    test_deps_missing();
    test_ee_action();
    test_duck();
    test_vad();
    test_speakers();
    test_transfer();
    test_clean_text();
    return test_summary();
}
