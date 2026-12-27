/* Qué suena: artistas, internet y consolas retro (funciones puras). */
#include "test_common.h"

#include <signal.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

#include "atlas.h"
#include "atlas_genre.h"
#include "atlas_nowplaying.h"

static AtlasGenreMap map;

static void test_main_artist(void)
{
    char out[128];

    TEST_ASSERT_EQ_INT(1, atlas_np_main_artist("Pete Tong,James Zabiela,Sandi Rivera", out, sizeof(out)));
    TEST_ASSERT_EQ_STR("Pete Tong", out);
    TEST_ASSERT_EQ_INT(1, atlas_np_main_artist("Bad Bunny x J Balvin", out, sizeof(out)));
    TEST_ASSERT_EQ_STR("Bad Bunny", out);
    TEST_ASSERT_EQ_INT(1, atlas_np_main_artist("Marc Anthony feat. Will Smith", out, sizeof(out)));
    TEST_ASSERT_EQ_STR("Marc Anthony", out);
    TEST_ASSERT_EQ_INT(1, atlas_np_main_artist("Romeo Santos; Usher", out, sizeof(out)));
    TEST_ASSERT_EQ_STR("Romeo Santos", out);
    /* «&» e «y» son parte del nombre */
    TEST_ASSERT_EQ_INT(0, atlas_np_main_artist("Simon & Garfunkel", out, sizeof(out)));
    TEST_ASSERT_EQ_STR("Simon & Garfunkel", out);
    TEST_ASSERT_EQ_INT(0, atlas_np_main_artist("Wisin y Yandel", out, sizeof(out)));
    TEST_ASSERT_EQ_INT(0, atlas_np_main_artist("  Héroes del Silencio ", out, sizeof(out)));
    TEST_ASSERT_EQ_STR("Héroes del Silencio", out);
    TEST_ASSERT_EQ_INT(0, atlas_np_main_artist(NULL, out, sizeof(out)));
    TEST_ASSERT_EQ_STR("", out);
    /* el separador al principio no corta en vacío */
    TEST_ASSERT_EQ_INT(0, atlas_np_main_artist(",raro", out, sizeof(out)));
}

static void test_cache_key(void)
{
    char a[96], b[96];
    size_t i;

    atlas_np_cache_key("Héctor Lavoe", a, sizeof(a));
    atlas_np_cache_key("hector lavoe", b, sizeof(b));
    TEST_ASSERT_EQ_STR(a, b);                       /* acentos y mayúsculas no cuentan */
    TEST_ASSERT(!strncmp(a, "hector_lavoe-", 13));
    atlas_np_cache_key("../../etc/passwd", a, sizeof(a));
    for (i = 0; a[i]; i++)
        TEST_ASSERT(a[i] != '/' && a[i] != '.');
    atlas_np_cache_key("Hector Lavoe2", b, sizeof(b));
    TEST_ASSERT(strcmp(a, b) != 0);
    atlas_np_cache_key("ザ・ピーナッツ", a, sizeof(a));   /* sin letras latinas: solo el hash */
    TEST_ASSERT_EQ_INT(8, (int)strlen(a));
    TEST_ASSERT(atlas_safe_name(a));
}

static void test_informative(void)
{
    TEST_ASSERT_EQ_INT(0, atlas_np_informative("::.R!V!.::"));
    TEST_ASSERT_EQ_INT(0, atlas_np_informative(""));
    TEST_ASSERT_EQ_INT(0, atlas_np_informative(NULL));
    TEST_ASSERT_EQ_INT(0, atlas_np_informative("(17)"));
    TEST_ASSERT_EQ_INT(1, atlas_np_informative("Reggae"));
    TEST_ASSERT_EQ_INT(1, atlas_np_informative("ABBA"));
    TEST_ASSERT_EQ_INT(1, atlas_np_informative("Maná"));
    TEST_ASSERT_EQ_INT(1, atlas_np_informative("ザ・ピーナッツ"));   /* no latino: se acepta */
}

static void test_musicbrainz(void)
{
    char fam[32];

    /* un género ajeno con más votos gana a la familia: nada */
    TEST_ASSERT_EQ_INT(0, atlas_np_classify_musicbrainz(&map,
        "{\"artists\":[{\"score\":100,\"tags\":[{\"count\":12,\"name\":\"reggae\"},{\"count\":3,\"name\":\"rock\"}]}]}",
        fam, sizeof(fam)));

    TEST_ASSERT_EQ_INT(1, atlas_np_classify_musicbrainz(&map,
        "{\"artists\":[{\"score\":100,\"name\":\"Héctor Lavoe\",\"tags\":["
        "{\"count\":5,\"name\":\"salsa\"},{\"count\":1,\"name\":\"latin\"},{\"count\":2,\"name\":\"bolero\"}]}]}",
        fam, sizeof(fam)));
    TEST_ASSERT_EQ_STR("salsa", fam);
    /* gana la etiqueta con más votos */
    TEST_ASSERT_EQ_INT(1, atlas_np_classify_musicbrainz(&map,
        "{\"artists\":[{\"score\":95,\"tags\":[{\"count\":1,\"name\":\"pop\"},{\"count\":4,\"name\":\"rock en español\"}]}]}",
        fam, sizeof(fam)));
    TEST_ASSERT_EQ_STR("rock", fam);
    /* empate salsa/merengue: tropical */
    TEST_ASSERT_EQ_INT(1, atlas_np_classify_musicbrainz(&map,
        "{\"artists\":[{\"score\":100,\"tags\":[{\"count\":1,\"name\":\"salsa\"},{\"count\":1,\"name\":\"merengue\"}]}]}",
        fam, sizeof(fam)));
    TEST_ASSERT_EQ_STR("tropical", fam);
    TEST_ASSERT_EQ_INT(1, atlas_np_classify_musicbrainz(&map,
        "{\"artists\":[{\"score\":100,\"tags\":[{\"count\":1,\"name\":\"merengue\"},{\"count\":1,\"name\":\"salsa\"}]}]}",
        fam, sizeof(fam)));
    TEST_ASSERT_EQ_STR("tropical", fam);
    /* artista encontrado sin etiquetas útiles: 0 */
    TEST_ASSERT_EQ_INT(0, atlas_np_classify_musicbrainz(&map,
        "{\"artists\":[{\"score\":100,\"tags\":[{\"count\":3,\"name\":\"latin\"}]}]}", fam, sizeof(fam)));
    TEST_ASSERT_EQ_INT(0, atlas_np_classify_musicbrainz(&map, "{\"artists\":[{\"score\":100}]}", fam, sizeof(fam)));
    /* poco parecido o vacío o roto: -1 */
    TEST_ASSERT_EQ_INT(-1, atlas_np_classify_musicbrainz(&map,
        "{\"artists\":[{\"score\":60,\"tags\":[{\"count\":3,\"name\":\"salsa\"}]}]}", fam, sizeof(fam)));
    TEST_ASSERT_EQ_INT(-1, atlas_np_classify_musicbrainz(&map, "{\"artists\":[]}", fam, sizeof(fam)));
    TEST_ASSERT_EQ_INT(-1, atlas_np_classify_musicbrainz(&map, "{\"error\":\"busy\"}", fam, sizeof(fam)));
    TEST_ASSERT_EQ_INT(-1, atlas_np_classify_musicbrainz(&map, "<html>", fam, sizeof(fam)));
    TEST_ASSERT_EQ_INT(-1, atlas_np_classify_musicbrainz(&map, NULL, fam, sizeof(fam)));
    TEST_ASSERT_EQ_STR("", fam);
}

static void test_itunes(void)
{
    char fam[32];
    const char *lavoe = "{\"resultCount\":1,\"results\":[{\"artistName\":\"Héctor Lavoe\","
                        "\"primaryGenreName\":\"Salsa y tropical\"}]}";

    /* «Salsa y tropical» es la categoría de todo lo caribeño: tropical */
    TEST_ASSERT_EQ_INT(1, atlas_np_classify_itunes(&map, lavoe, "Hector Lavoe", fam, sizeof(fam)));
    TEST_ASSERT_EQ_STR("tropical", fam);
    /* otro artista con nombre parecido: no vale */
    TEST_ASSERT_EQ_INT(-1, atlas_np_classify_itunes(&map, lavoe, "Hector", fam, sizeof(fam)));
    TEST_ASSERT_EQ_INT(1, atlas_np_classify_itunes(&map,
        "{\"results\":[{\"artistName\":\"Bad Bunny\",\"primaryGenreName\":\"Urbano latino\"}]}", NULL, fam, sizeof(fam)));
    TEST_ASSERT_EQ_STR("urbano", fam);
    TEST_ASSERT_EQ_INT(1, atlas_np_classify_itunes(&map,
        "{\"results\":[{\"artistName\":\"Pete Tong\",\"primaryGenreName\":\"Dance\"}]}", "Pete Tong", fam, sizeof(fam)));
    TEST_ASSERT_EQ_STR("electronica", fam);
    TEST_ASSERT_EQ_INT(0, atlas_np_classify_itunes(&map,
        "{\"results\":[{\"artistName\":\"Juan Luis Guerra\",\"primaryGenreName\":\"Música latina\"}]}",
        "Juan Luis Guerra", fam, sizeof(fam)));
    TEST_ASSERT_EQ_INT(-1, atlas_np_classify_itunes(&map, "{\"results\":[]}", "x", fam, sizeof(fam)));
    TEST_ASSERT_EQ_INT(-1, atlas_np_classify_itunes(&map, "roto", "x", fam, sizeof(fam)));
}

static void test_libretro_core(void)
{
    char core[64];

    TEST_ASSERT_EQ_INT(1, atlas_np_libretro_core(
        "55d0-55e0 r--p 00000000 08:01 1 /usr/lib/libc.so.6\n"
        "7f00-7f10 r-xp 00000000 08:01 2 /home/u/libretro/cores/snes9x_libretro.so\n", core, sizeof(core)));
    TEST_ASSERT_EQ_STR("snes9x", core);
    TEST_ASSERT_EQ_INT(1, atlas_np_libretro_core(
        "7f00-7f10 r-xp 00000000 08:01 2 /c/genesis_plus_gx_libretro.so (deleted)\n", core, sizeof(core)));
    TEST_ASSERT_EQ_STR("genesis_plus_gx", core);
    TEST_ASSERT_EQ_INT(1, atlas_np_libretro_core("1-2 r-xp 0 0:0 3 /c/Libretro-snes9x_libretro.so\n", core, sizeof(core)));
    TEST_ASSERT_EQ_STR("Libretro-snes9x", core);
    TEST_ASSERT_EQ_INT(0, atlas_np_libretro_core("1-2 r-xp 0 0:0 3 /usr/lib/libretro_helper.txt\n[heap]\n", core, sizeof(core)));
    TEST_ASSERT_EQ_STR("", core);
    TEST_ASSERT_EQ_INT(0, atlas_np_libretro_core(NULL, core, sizeof(core)));
}

static void test_retro_rule(void)
{
    char fam[32];
    char *map_txt = atlas_read_file("rules/retro.map", 1 << 20);

    TEST_ASSERT_NOT_NULL(map_txt);
    if (!map_txt)
        return;
    TEST_ASSERT_EQ_INT(1, atlas_np_retro_rule(map_txt, "core", "mesen", fam, sizeof(fam)));
    TEST_ASSERT_EQ_STR("retro8", fam);
    TEST_ASSERT_EQ_INT(1, atlas_np_retro_rule(map_txt, "core", "mesen-s", fam, sizeof(fam)));
    TEST_ASSERT_EQ_STR("retro16", fam);
    TEST_ASSERT_EQ_INT(1, atlas_np_retro_rule(map_txt, "core", "Libretro-snes9x", fam, sizeof(fam)));
    TEST_ASSERT_EQ_STR("retro16", fam);
    TEST_ASSERT_EQ_INT(1, atlas_np_retro_rule(map_txt, "core", "bsnes_hd_beta", fam, sizeof(fam)));
    TEST_ASSERT_EQ_INT(2, atlas_np_retro_rule(map_txt, "core", "genesis_plus_gx", fam, sizeof(fam)));
    TEST_ASSERT_EQ_INT(3, atlas_np_retro_rule(map_txt, "core", "pcsx2", fam, sizeof(fam)));     /* PS2: moderna */
    TEST_ASSERT_EQ_STR("", fam);
    TEST_ASSERT_EQ_INT(3, atlas_np_retro_rule(map_txt, "core", "AEpcsx2", fam, sizeof(fam)));
    TEST_ASSERT_EQ_INT(3, atlas_np_retro_rule(map_txt, "core", "mednafen_psx_hw", fam, sizeof(fam)));
    TEST_ASSERT_EQ_INT(3, atlas_np_retro_rule(map_txt, "core", "swanstation", fam, sizeof(fam)));
    TEST_ASSERT_EQ_INT(3, atlas_np_retro_rule(map_txt, "core", "rpcs3", fam, sizeof(fam)));
    TEST_ASSERT_EQ_INT(3, atlas_np_retro_rule(map_txt, "core", "x1box", fam, sizeof(fam)));
    TEST_ASSERT_EQ_INT(3, atlas_np_retro_rule(map_txt, "core", "xemu_chihiro", fam, sizeof(fam)));
    TEST_ASSERT_EQ_INT(3, atlas_np_retro_rule(map_txt, "core", "xenia_edge", fam, sizeof(fam)));
    TEST_ASSERT_EQ_INT(1, atlas_np_retro_rule(map_txt, "core", "mednafen_pce_fast", fam, sizeof(fam)));
    TEST_ASSERT_EQ_INT(0, atlas_np_retro_rule(map_txt, "core", "dosbox_pure", fam, sizeof(fam)));  /* no está */
    TEST_ASSERT_EQ_INT(1, atlas_np_retro_rule(map_txt, "bin", "sm-nshvc", fam, sizeof(fam)));     /* port de SNES */
    TEST_ASSERT_EQ_STR("retro16", fam);
    TEST_ASSERT_EQ_INT(1, atlas_np_retro_rule(map_txt, "bin", "spcdeck-gui", fam, sizeof(fam)));  /* música .spc */
    TEST_ASSERT_EQ_STR("retro16", fam);
    TEST_ASSERT_EQ_INT(3, atlas_np_retro_rule(map_txt, "bin", "nfsmw-linux", fam, sizeof(fam)));  /* ports modernos */
    TEST_ASSERT_EQ_INT(3, atlas_np_retro_rule(map_txt, "bin", "savagewind", fam, sizeof(fam)));
    TEST_ASSERT_EQ_INT(1, atlas_np_retro_rule(map_txt, "bin", "snes9x-gtk", fam, sizeof(fam)));
    TEST_ASSERT_EQ_STR("retro16", fam);
    TEST_ASSERT_EQ_INT(2, atlas_np_retro_rule(map_txt, "bin", "mgba-qt", fam, sizeof(fam)));
    TEST_ASSERT_EQ_INT(1, atlas_np_retro_rule(map_txt, "ext", "SMS", fam, sizeof(fam)));
    TEST_ASSERT_EQ_STR("retro8", fam);
    TEST_ASSERT_EQ_INT(1, atlas_np_retro_rule(map_txt, "ext", "md", fam, sizeof(fam)));
    TEST_ASSERT_EQ_STR("retro16", fam);
    TEST_ASSERT_EQ_INT(0, atlas_np_retro_rule(map_txt, "ext", "iso", fam, sizeof(fam)));
    TEST_ASSERT_EQ_INT(0, atlas_np_retro_rule(map_txt, "ext", "", fam, sizeof(fam)));
    /* «-» y orden: la primera regla manda (las del usuario van antes) */
    TEST_ASSERT_EQ_INT(3, atlas_np_retro_rule("core mesen -\ncore mesen retro8\n", "core", "mesen", fam, sizeof(fam)));
    TEST_ASSERT_EQ_INT(0, atlas_np_retro_rule(NULL, "core", "mesen", fam, sizeof(fam)));
    free(map_txt);
}

static void test_radio(void)
{
    char out[256];

    /* emisora = URL de red sin duración */
    TEST_ASSERT_EQ_INT(1, atlas_np_is_radio("file: https://radio.example/live.mp3\nTitle: A - B\nPos: 0\nOK\n"));
    TEST_ASSERT_EQ_INT(1, atlas_np_is_radio("file: HTTP://radio.example:8000/\nOK\n"));
    TEST_ASSERT_EQ_INT(0, atlas_np_is_radio("file: http://nas/cancion.flac\nTime: 215\nduration: 215.3\nOK\n"));
    TEST_ASSERT_EQ_INT(0, atlas_np_is_radio("file: Salsa/Lavoe/El cantante.mp3\nOK\n"));
    TEST_ASSERT_EQ_INT(0, atlas_np_is_radio("file: cdda:///dev/sr0/1\nOK\n"));
    TEST_ASSERT_EQ_INT(0, atlas_np_is_radio("OK\n"));
    TEST_ASSERT_EQ_INT(0, atlas_np_is_radio(NULL));

    /* el artista viene dentro del título */
    TEST_ASSERT_EQ_INT(1, atlas_np_radio_artist("Héctor Lavoe - El cantante", "La Mejor", out, sizeof(out)));
    TEST_ASSERT_EQ_STR("Héctor Lavoe", out);
    TEST_ASSERT_EQ_INT(1, atlas_np_radio_artist("Queen - Bohemian Rhapsody - Live", NULL, out, sizeof(out)));
    TEST_ASSERT_EQ_STR("Queen", out);
    TEST_ASSERT_EQ_INT(0, atlas_np_radio_artist("Mi Radio - En directo", "MI RADIO", out, sizeof(out)));
    TEST_ASSERT_EQ_STR("", out);
    TEST_ASSERT_EQ_INT(0, atlas_np_radio_artist("Noticias", "x", out, sizeof(out)));
    TEST_ASSERT_EQ_INT(0, atlas_np_radio_artist(" - Sin artista", "x", out, sizeof(out)));
    TEST_ASSERT_EQ_INT(0, atlas_np_radio_artist(NULL, NULL, out, sizeof(out)));

    /* nombre de la emisora o géneros sueltos */
    TEST_ASSERT_EQ_INT(1, atlas_np_text_family(&map, "Salsa FM 98.5", out, sizeof(out)));
    TEST_ASSERT_EQ_STR("salsa", out);
    TEST_ASSERT_EQ_INT(1, atlas_np_text_family(&map, "Ibiza Global Radio", out, sizeof(out)));
    TEST_ASSERT_EQ_STR("electronica", out);
    TEST_ASSERT_EQ_INT(1, atlas_np_text_family(&map, "Greatest Hits Pop", out, sizeof(out)));
    TEST_ASSERT_EQ_STR("pop", out);
    TEST_ASSERT_EQ_INT(0, atlas_np_text_family(&map, "Radio Nacional", out, sizeof(out)));
    TEST_ASSERT_EQ_STR("", out);
    TEST_ASSERT_EQ_INT(0, atlas_np_text_family(&map, "", out, sizeof(out)));

    /* en un nombre, «house» o «club» son palabras corrientes */
    TEST_ASSERT_EQ_INT(0, atlas_np_station_name_family(&map, "From the house", out, sizeof(out)));
    TEST_ASSERT_EQ_STR("", out);
    TEST_ASSERT_EQ_INT(0, atlas_np_station_name_family(&map, "Club Social Radio", out, sizeof(out)));
    TEST_ASSERT_EQ_INT(0, atlas_np_station_name_family(&map, NULL, out, sizeof(out)));
    TEST_ASSERT_EQ_INT(1, atlas_np_station_name_family(&map, "Salsa Club", out, sizeof(out)));
    TEST_ASSERT_EQ_STR("salsa", out);
    TEST_ASSERT_EQ_INT(1, atlas_np_station_name_family(&map, "Hip-Hop Nation", out, sizeof(out)));
    TEST_ASSERT_EQ_STR("urbano", out);

    /* cabeceras: tras una redirección vale la última respuesta */
    TEST_ASSERT_EQ_INT(1, atlas_np_icy_genre("HTTP/1.0 302 Found\r\nLocation: x\r\n\r\nHTTP/1.0 200 OK\r\n"
                                             "Icy-Name: X\r\nIcy-Genre: House,Dance\r\n\r\n", out, sizeof(out)));
    TEST_ASSERT_EQ_STR("House,Dance", out);
    TEST_ASSERT_EQ_INT(0, atlas_np_icy_genre("HTTP/1.0 200 OK\r\nicy-genre:\r\n\r\n", out, sizeof(out)));
    TEST_ASSERT_EQ_INT(0, atlas_np_icy_genre(NULL, out, sizeof(out)));
}

/* MPD de mentira: contesta a cada conexión con la siguiente canción (o con
 * una biblioteca vacía si le piden una votación). */
static pid_t fake_mpd(const char *path, const char *const songs[])
{
    struct sockaddr_un sa = { .sun_family = AF_UNIX };
    int srv = socket(AF_UNIX, SOCK_STREAM, 0), i = 0;
    pid_t pid;

    snprintf(sa.sun_path, sizeof(sa.sun_path), "%s", path);
    if (srv < 0 || bind(srv, (struct sockaddr *)&sa, sizeof(sa)) != 0 || listen(srv, 4) != 0 || (pid = fork()) < 0)
        return -1;
    if (pid) {
        close(srv);
        return pid;
    }
    for (;;) {
        char cmd[2048];
        ssize_t r;
        int c = accept(srv, NULL, NULL);
        dprintf(c, "OK MPD 0.24.0\n");
        while ((r = read(c, cmd, sizeof(cmd) - 1)) > 0) {
            cmd[r] = '\0';
            if (!strncmp(cmd, "currentsong", 11))
                dprintf(c, "%sOK\n", songs[i] ? songs[i++] : "");
            else
                dprintf(c, "OK\n");
        }
        close(c);
    }
}

static void test_radio_mpd(void)
{
    /* la misma emisora todo el rato: solo cambia lo que anuncia */
    static const char *const songs[] = {
        "file: http://127.0.0.1:1/live\nName: Radio Uno\nTitle: Noticias\n",
        "file: http://127.0.0.1:1/live\nName: Radio Uno\nTitle: X - Y\nGenre: Salsa\n",
        "file: http://127.0.0.1:1/live\nName: Rock FM\nTitle: X - Y\n",
        "file: http://127.0.0.1:1/live\nTitle: Noticias\n",
        "file: http://127.0.0.1:1/live\nName: From the house\nTitle: X - Y\n",
        "file: Jazz/x.flac\nduration: 10.0\n",
        NULL };
    char dir[] = "/tmp/atlas-np-XXXXXX", sock[64], fam[32], why[256];
    pid_t pid;

    TEST_ASSERT_NOT_NULL(mkdtemp(dir));
    snprintf(sock, sizeof(sock), "%s/mpd", dir);
    setenv("ATLAS_DATA_DIR", ".", 1);
    TEST_ASSERT_EQ_INT(0, atlas_conf_set("eq.online_lookup", "no"));   /* sin red en las pruebas */
    TEST_ASSERT_EQ_INT(0, atlas_conf_set("eq.mpd", sock));
    pid = fake_mpd(sock, songs);
    TEST_ASSERT(pid > 0);
    if (pid > 0) {
        TEST_ASSERT_EQ_INT(ATLAS_NP_FAMILY, atlas_np_mpd_family(fam, sizeof(fam), why, sizeof(why)));
        TEST_ASSERT_EQ_STR(ATLAS_NP_RADIO, fam);          /* sin pistas: preset de radio, nunca «no sé» */
        TEST_ASSERT_NOT_NULL(strstr(why, "Radio Uno"));
        TEST_ASSERT_EQ_INT(ATLAS_NP_FAMILY, atlas_np_mpd_family(fam, sizeof(fam), why, sizeof(why)));
        TEST_ASSERT_EQ_STR("salsa", fam);
        TEST_ASSERT_EQ_INT(ATLAS_NP_FAMILY, atlas_np_mpd_family(fam, sizeof(fam), why, sizeof(why)));
        TEST_ASSERT_EQ_STR("rock", fam);
        TEST_ASSERT_EQ_INT(ATLAS_NP_FAMILY, atlas_np_mpd_family(fam, sizeof(fam), why, sizeof(why)));
        TEST_ASSERT_EQ_STR(ATLAS_NP_RADIO, fam);
        TEST_ASSERT_NOT_NULL(strstr(why, "127.0.0.1:1"));  /* sin nombre: se dice el servidor */
        TEST_ASSERT_EQ_INT(ATLAS_NP_FAMILY, atlas_np_mpd_family(fam, sizeof(fam), why, sizeof(why)));
        TEST_ASSERT_EQ_STR(ATLAS_NP_RADIO, fam);           /* el nombre no la hace electrónica */
        TEST_ASSERT_EQ_INT(ATLAS_NP_NONE, atlas_np_mpd_family(fam, sizeof(fam), why, sizeof(why)));
        TEST_ASSERT_EQ_STR("", fam);                       /* un archivo sigue como antes */
        kill(pid, SIGKILL);
        waitpid(pid, NULL, 0);
    }
    unlink(sock);
    rmdir(dir);
}

static void test_history(void)
{
    char path[512];
    const char *lpl =
        "{\"version\":\"1.5\",\"items\":["
        "{\"path\":\"/g/Sonic.zip#Sonic.md\",\"core_path\":\"/x/cores/genesis_plus_gx_libretro.so\"},"
        "{\"path\":\"/g/Contra (J).nes\",\"core_path\":\"/y/mesen_libretro.so\"},"
        "{\"path\":\"/g/Alex Kidd.sms\",\"core_path\":\"/x/cores/genesis_plus_gx_libretro.so\"}]}";

    /* el más reciente con ese núcleo (el historial empieza por el último) */
    TEST_ASSERT_EQ_INT(1, atlas_np_history_content(lpl, "genesis_plus_gx", path, sizeof(path)));
    TEST_ASSERT_EQ_STR("/g/Sonic.zip#Sonic.md", path);
    TEST_ASSERT_EQ_INT(1, atlas_np_history_content(lpl, "mesen", path, sizeof(path)));
    TEST_ASSERT_EQ_INT(0, atlas_np_history_content(lpl, "snes9x", path, sizeof(path)));
    TEST_ASSERT_EQ_STR("", path);
    TEST_ASSERT_EQ_INT(0, atlas_np_history_content("roto", "mesen", path, sizeof(path)));
    TEST_ASSERT_EQ_INT(0, atlas_np_history_content(NULL, "mesen", path, sizeof(path)));
}

int main(void)
{
    char *txt = atlas_read_file("rules/genres.map", 1 << 20);
    atlas_genre_map_parse(&map, txt);
    free(txt);

    test_main_artist();
    test_cache_key();
    test_informative();
    test_musicbrainz();
    test_itunes();
    test_libretro_core();
    test_retro_rule();
    test_radio();
    test_radio_mpd();
    test_history();
    atlas_genre_map_free(&map);
    return test_summary();
}
