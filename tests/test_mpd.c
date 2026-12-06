/* Cliente MPD mínimo: comillas del protocolo, filtros, respuestas y dirección. */
#include "test_common.h"

#include "atlas.h"
#include "atlas_mpd.h"

#include <stdlib.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

static void test_quote(void)
{
    char out[64];

    TEST_ASSERT_EQ(atlas_mpd_quote("Hector Lavoe", out, sizeof(out)), 0);
    TEST_ASSERT_EQ_STR("\"Hector Lavoe\"", out);
    TEST_ASSERT_EQ(atlas_mpd_quote("a\"b\\c", out, sizeof(out)), 0);
    TEST_ASSERT_EQ_STR("\"a\\\"b\\\\c\"", out);
    TEST_ASSERT_EQ(atlas_mpd_quote("", out, sizeof(out)), 0);
    TEST_ASSERT_EQ_STR("\"\"", out);
    /* no cabe: error, nunca a medias */
    TEST_ASSERT_EQ(atlas_mpd_quote("abcdef", out, 7), -1);
    /* un salto de línea partiría el comando en dos */
    TEST_ASSERT_EQ(atlas_mpd_quote("a\nclose", out, sizeof(out)), -1);
}

static void test_filter(void)
{
    char out[256];

    /* (Artist == "v") y luego todo entre comillas para el protocolo */
    TEST_ASSERT_EQ(atlas_mpd_filter_arg("Artist", "==", "Hector Lavoe", out, sizeof(out)), 0);
    TEST_ASSERT_EQ_STR("\"(Artist == \\\"Hector Lavoe\\\")\"", out);
    TEST_ASSERT_EQ(atlas_mpd_filter_arg("base", NULL, "MUSIC/The Pro/Salsa", out, sizeof(out)), 0);
    TEST_ASSERT_EQ_STR("\"(base \\\"MUSIC/The Pro/Salsa\\\")\"", out);
    /* comillas dentro del valor: doble escape (filtro y protocolo) */
    TEST_ASSERT_EQ(atlas_mpd_filter_arg("Artist", "==", "x\" y", out, sizeof(out)), 0);
    TEST_ASSERT_EQ_STR("\"(Artist == \\\"x\\\\\\\" y\\\")\"", out);
    TEST_ASSERT_EQ(atlas_mpd_filter_arg("Artist", "==", "a\nb", out, sizeof(out)), -1);
    TEST_ASSERT_EQ(atlas_mpd_filter_arg("Artist", "==", "Hector", out, 10), -1);
}

static void test_reply(void)
{
    const char *song =
        "file: MUSIC/The Pro/Salsa/x.mp3\n"
        "Artist: Hector Lavoe\n"
        "AlbumArtist: Fania All Stars\n"
        "Genre: Salsa\n"
        "Genre: Latin\n"
        "Title: El Cantante\n"
        "OK\n";
    char v[128];

    TEST_ASSERT_EQ(atlas_mpd_field(song, "file", v, sizeof(v)), 0);
    TEST_ASSERT_EQ_STR("MUSIC/The Pro/Salsa/x.mp3", v);
    TEST_ASSERT_EQ(atlas_mpd_field(song, "Artist", v, sizeof(v)), 0);
    TEST_ASSERT_EQ_STR("Hector Lavoe", v);   /* no confunde con AlbumArtist */
    TEST_ASSERT_EQ(atlas_mpd_field(song, "AlbumArtist", v, sizeof(v)), 0);
    TEST_ASSERT_EQ_STR("Fania All Stars", v);
    /* varias etiquetas Genre: se juntan con ";" */
    TEST_ASSERT_EQ(atlas_mpd_field(song, "Genre", v, sizeof(v)), 0);
    TEST_ASSERT_EQ_STR("Salsa;Latin", v);
    TEST_ASSERT_EQ(atlas_mpd_field(song, "Date", v, sizeof(v)), -1);
    TEST_ASSERT_EQ_STR("", v);
    TEST_ASSERT_EQ(atlas_mpd_field(NULL, "file", v, sizeof(v)), -1);

    TEST_ASSERT_EQ(atlas_mpd_reply_end("OK\n"), 1);
    TEST_ASSERT_EQ(atlas_mpd_reply_end("file: a\nOK\n"), 1);
    TEST_ASSERT_EQ(atlas_mpd_reply_end("ACK [50@0] {x} no\n"), -1);
    TEST_ASSERT_EQ(atlas_mpd_reply_end("file: a\nACK [50@0] {x} no\n"), -1);
    TEST_ASSERT_EQ(atlas_mpd_reply_end("file: a\nO"), 0);
    TEST_ASSERT_EQ(atlas_mpd_reply_end("Title: OK\n"), 0);   /* "OK" dentro de un valor no cierra */
    TEST_ASSERT_EQ(atlas_mpd_reply_end(""), 0);

    TEST_ASSERT_EQ(atlas_mpd_idle_changes("changed: player\nOK\n"), ATLAS_MPD_PLAYER);
    TEST_ASSERT_EQ(atlas_mpd_idle_changes("changed: database\nchanged: player\nOK\n"),
                   ATLAS_MPD_PLAYER | ATLAS_MPD_DATABASE);
    TEST_ASSERT_EQ(atlas_mpd_idle_changes("OK\n"), 0);
}

static void test_where(void)
{
    AtlasMpdAddr a;

    TEST_ASSERT_EQ(atlas_mpd_parse_addr("/run/user/1000/mpd/socket", NULL, &a), 0);
    TEST_ASSERT_EQ(a.is_unix, 1);
    TEST_ASSERT_EQ_STR("/run/user/1000/mpd/socket", a.host);
    TEST_ASSERT_EQ(atlas_mpd_parse_addr("127.0.0.1:6601", NULL, &a), 0);
    TEST_ASSERT_EQ(a.is_unix, 0);
    TEST_ASSERT_EQ_STR("127.0.0.1", a.host);
    TEST_ASSERT_EQ_STR("6601", a.port);
    /* MPD_HOST con contraseña («clave@host»): solo el host; puerto aparte */
    TEST_ASSERT_EQ(atlas_mpd_parse_addr("secreto@localhost", "6602", &a), 0);
    TEST_ASSERT_EQ_STR("localhost", a.host);
    TEST_ASSERT_EQ_STR("6602", a.port);
    TEST_ASSERT_EQ(atlas_mpd_parse_addr("localhost", NULL, &a), 0);
    TEST_ASSERT_EQ_STR("6600", a.port);
    TEST_ASSERT_EQ(atlas_mpd_parse_addr("", NULL, &a), -1);
    TEST_ASSERT_EQ(atlas_mpd_parse_addr("host:abc", NULL, &a), -1);
}

static void test_connect_refused(void)
{
    /* sin MPD en esa ruta: falla rápido, sin colgarse */
    AtlasMpd c;
    long long t0 = atlas_now_ms();
    TEST_ASSERT_EQ(atlas_mpd_connect(&c, "/nonexistent/atlas-mpd.sock", 300), -1);
    TEST_ASSERT(atlas_now_ms() - t0 < 400);
    TEST_ASSERT_EQ(c.fd, -1);
    atlas_mpd_close(&c);   /* cerrar uno que no abrió no rompe nada */
}

/* Servidor MPD de mentira que tarda en saludar: el cliente ve EAGAIN
 * con un búfer recién reservado. Antes de conectar se ensucia la memoria
 * con '\n' (regresión: se tomaban restos por el saludo). */
static void test_slow_greeting(void)
{
    char path[108], *junk, *reply = NULL, buf[256];
    struct sockaddr_un sa = { .sun_family = AF_UNIX };
    int ls, i;
    pid_t pid;
    AtlasMpd c;

    snprintf(path, sizeof(path), "/tmp/atlas-test-mpd-%d.sock", (int)getpid());
    unlink(path);
    snprintf(sa.sun_path, sizeof(sa.sun_path), "%s", path);
    ls = socket(AF_UNIX, SOCK_STREAM, 0);
    TEST_ASSERT(ls >= 0 && bind(ls, (struct sockaddr *)&sa, sizeof(sa)) == 0 && listen(ls, 1) == 0);
    pid = fork();
    if (pid == 0) {
        int fd = accept(ls, NULL, NULL);
        ssize_t r;
        usleep(80 * 1000);
        if (write(fd, "OK MPD 0.25.0\n", 14) != 14)
            _exit(1);
        r = read(fd, buf, sizeof(buf));
        usleep(30 * 1000);
        if (r > 0 && write(fd, "file: a.mp3\nOK\n", 16) != 16)
            _exit(1);
        close(fd);
        _exit(0);
    }
    for (i = 0; i < 64; i++) {           /* restos con saltos de línea */
        junk = malloc(16384);
        memset(junk, '\n', 16384);
        free(junk);
    }
    TEST_ASSERT_EQ_INT(0, atlas_mpd_connect(&c, path, 2000));
    TEST_ASSERT_EQ_INT(0, atlas_mpd_command(&c, "currentsong", &reply, 2000));
    TEST_ASSERT_EQ_STR("file: a.mp3\nOK\n", reply ? reply : "");
    free(reply);
    atlas_mpd_close(&c);
    waitpid(pid, NULL, 0);
    close(ls);
    unlink(path);
}

int main(void)
{
    test_quote();
    test_filter();
    test_reply();
    test_where();
    test_connect_refused();
    test_slow_greeting();
    return test_summary();
}
