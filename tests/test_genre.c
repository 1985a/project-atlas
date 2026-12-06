/* Familias de género para el ecualizador: normalización, mapa, ruta y votos. */
#include "test_common.h"

#include "atlas.h"
#include "atlas_genre.h"

static const char *MAP =
    "# comentario\n"
    "salsa       salsa* timba son_cubano\n"
    "tropical    merengue* bachata* tipico\n"
    "urbano      reggaeton* reggaet* hip_hop* rap trap* dembow*\n"
    "rock        *rock* *metal* punk*\n"
    "pop         pop* balada* baladas\n"
    "electronica house* trance* techno* electronic* edm\n"
    "retro8      ext:nsf ext:nsfe ext:gbs chiptune\n"
    "retro16     ext:spc ext:vgm ext:vgz\n"
    "-           latin* latino* latina other* unknown desconocido* genre misc* varios *www* *com *net\n";

static AtlasGenreMap map;

static void test_normalize(void)
{
    char out[64];

    atlas_genre_normalize("  Música   TROPICAL ", out, sizeof(out));
    TEST_ASSERT_EQ_STR("musica tropical", out);
    atlas_genre_normalize("Hip-Hop/Rap", out, sizeof(out));
    TEST_ASSERT_EQ_STR("hip hop rap", out);
    atlas_genre_normalize("(17)Rock", out, sizeof(out));
    TEST_ASSERT_EQ_STR("rock", out);
    atlas_genre_normalize("Reggaetón", out, sizeof(out));
    TEST_ASSERT_EQ_STR("reggaeton", out);
    atlas_genre_normalize("BACHATA", out, sizeof(out));
    TEST_ASSERT_EQ_STR("bachata", out);
    atlas_genre_normalize("Ñoño Ü", out, sizeof(out));
    TEST_ASSERT_EQ_STR("nono u", out);
    atlas_genre_normalize("", out, sizeof(out));
    TEST_ASSERT_EQ_STR("", out);
    /* búfer pequeño: se corta sin desbordar */
    atlas_genre_normalize("merengue tipico", out, 6);
    TEST_ASSERT_EQ_STR("meren", out);
}

static void test_classify(void)
{
    char fam[32];

    TEST_ASSERT_EQ(atlas_genre_classify(&map, "Salsa", fam, sizeof(fam)), ATLAS_GENRE_FAMILY);
    TEST_ASSERT_EQ_STR("salsa", fam);
    TEST_ASSERT_EQ(atlas_genre_classify(&map, "BACHATA", fam, sizeof(fam)), ATLAS_GENRE_FAMILY);
    TEST_ASSERT_EQ_STR("tropical", fam);
    TEST_ASSERT_EQ(atlas_genre_classify(&map, "Reggaetón", fam, sizeof(fam)), ATLAS_GENRE_FAMILY);
    TEST_ASSERT_EQ_STR("urbano", fam);
    TEST_ASSERT_EQ(atlas_genre_classify(&map, "Industrial Metal", fam, sizeof(fam)), ATLAS_GENRE_FAMILY);
    TEST_ASSERT_EQ_STR("rock", fam);
    TEST_ASSERT_EQ(atlas_genre_classify(&map, "Hip-Hop", fam, sizeof(fam)), ATLAS_GENRE_FAMILY);
    TEST_ASSERT_EQ_STR("urbano", fam);
    /* varias partes: la primera que informa */
    TEST_ASSERT_EQ(atlas_genre_classify(&map, "Latin; Salsa", fam, sizeof(fam)), ATLAS_GENRE_FAMILY);
    TEST_ASSERT_EQ_STR("salsa", fam);
    TEST_ASSERT_EQ(atlas_genre_classify(&map, "Pop/Rock", fam, sizeof(fam)), ATLAS_GENRE_FAMILY);
    TEST_ASSERT_EQ_STR("pop", fam);
    /* ID3v1 numérico */
    TEST_ASSERT_EQ(atlas_genre_classify(&map, "(143)", fam, sizeof(fam)), ATLAS_GENRE_FAMILY);
    TEST_ASSERT_EQ_STR("salsa", fam);
    TEST_ASSERT_EQ(atlas_genre_classify(&map, "17", fam, sizeof(fam)), ATLAS_GENRE_FAMILY);
    TEST_ASSERT_EQ_STR("rock", fam);
    /* no informan */
    TEST_ASSERT_EQ(atlas_genre_classify(&map, "Latin", fam, sizeof(fam)), ATLAS_GENRE_NONE);
    TEST_ASSERT_EQ(atlas_genre_classify(&map, "Www.FlowHoT.NeT", fam, sizeof(fam)), ATLAS_GENRE_NONE);
    TEST_ASSERT_EQ(atlas_genre_classify(&map, "(86)", fam, sizeof(fam)), ATLAS_GENRE_NONE);
    TEST_ASSERT_EQ(atlas_genre_classify(&map, "", fam, sizeof(fam)), ATLAS_GENRE_NONE);
    TEST_ASSERT_EQ(atlas_genre_classify(&map, NULL, fam, sizeof(fam)), ATLAS_GENRE_NONE);
    TEST_ASSERT_EQ(atlas_genre_classify(&map, "2005", fam, sizeof(fam)), ATLAS_GENRE_NONE);
    /* informa, pero no es una familia nuestra */
    TEST_ASSERT_EQ(atlas_genre_classify(&map, "Bolero", fam, sizeof(fam)), ATLAS_GENRE_OTHER);
    TEST_ASSERT_EQ_STR("", fam);
}

static void test_path(void)
{
    char fam[32];

    TEST_ASSERT_EQ(atlas_genre_from_path(&map, "MUSIC/The Pro/Salsa/Hector Lavoe - El Cantante.mp3",
                                         fam, sizeof(fam)), ATLAS_GENRE_FAMILY);
    TEST_ASSERT_EQ_STR("salsa", fam);
    TEST_ASSERT_EQ(atlas_genre_from_path(&map, "MUSIC/The Pro/Bachatas/x.mp3", fam, sizeof(fam)),
                   ATLAS_GENRE_FAMILY);
    TEST_ASSERT_EQ_STR("tropical", fam);
    /* la carpeta más profunda manda */
    TEST_ASSERT_EQ(atlas_genre_from_path(&map, "Rock/Baladas/x.mp3", fam, sizeof(fam)), ATLAS_GENRE_FAMILY);
    TEST_ASSERT_EQ_STR("pop", fam);
    /* el nombre del archivo no cuenta: un título no es un género */
    TEST_ASSERT_EQ(atlas_genre_from_path(&map, "MUSIC/2023/Salsa.mp3", fam, sizeof(fam)), ATLAS_GENRE_NONE);
    TEST_ASSERT_EQ(atlas_genre_from_path(&map, "MUSIC/VIEJAS/Music/x.mp3", fam, sizeof(fam)), ATLAS_GENRE_NONE);
    /* música de consola por extensión */
    TEST_ASSERT_EQ(atlas_genre_from_path(&map, "Super Castlevania-000.spc", fam, sizeof(fam)), ATLAS_GENRE_FAMILY);
    TEST_ASSERT_EQ_STR("retro16", fam);
    TEST_ASSERT_EQ(atlas_genre_from_path(&map, "nes/Contra.NSF", fam, sizeof(fam)), ATLAS_GENRE_FAMILY);
    TEST_ASSERT_EQ_STR("retro8", fam);
    /* subcanción de gme: "juego.spc/1" */
    TEST_ASSERT_EQ(atlas_genre_from_path(&map, "OST/game.nsf/3", fam, sizeof(fam)), ATLAS_GENRE_FAMILY);
    TEST_ASSERT_EQ_STR("retro8", fam);
    TEST_ASSERT_EQ(atlas_genre_from_path(&map, "", fam, sizeof(fam)), ATLAS_GENRE_NONE);
    TEST_ASSERT_EQ(atlas_genre_from_path(&map, NULL, fam, sizeof(fam)), ATLAS_GENRE_NONE);
}

static void test_vote(void)
{
    char fam[32];

    /* respuesta real de MPD a `count ... group genre` */
    TEST_ASSERT_EQ(atlas_genre_vote(&map,
                                    "Genre: \nsongs: 40\nplaytime: 9000\n"
                                    "Genre: Latin\nsongs: 30\nplaytime: 8000\n"
                                    "Genre: Salsa\nsongs: 12\nplaytime: 3000\n"
                                    "Genre: SALSA\nsongs: 3\nplaytime: 700\n"
                                    "Genre: Bolero\nsongs: 4\nplaytime: 900\n"
                                    "OK\n", fam, sizeof(fam)), ATLAS_GENRE_FAMILY);
    TEST_ASSERT_EQ_STR("salsa", fam);
    /* sin mayoría: 5 salsa frente a 6 de otro género que informa */
    TEST_ASSERT_EQ(atlas_genre_vote(&map,
                                    "Genre: Salsa\nsongs: 5\nGenre: Bolero\nsongs: 6\nOK\n", fam, sizeof(fam)),
                   ATLAS_GENRE_OTHER);
    /* una sola canción no basta */
    TEST_ASSERT_EQ(atlas_genre_vote(&map, "Genre: Rock\nsongs: 1\nOK\n", fam, sizeof(fam)), ATLAS_GENRE_NONE);
    /* solo etiquetas que no informan */
    TEST_ASSERT_EQ(atlas_genre_vote(&map, "Genre: Latin\nsongs: 50\nGenre: \nsongs: 9\nOK\n", fam, sizeof(fam)),
                   ATLAS_GENRE_NONE);
    /* respuesta de error o vacía */
    TEST_ASSERT_EQ(atlas_genre_vote(&map, "ACK [2@0] {count} oops\n", fam, sizeof(fam)), ATLAS_GENRE_NONE);
    TEST_ASSERT_EQ(atlas_genre_vote(&map, "", fam, sizeof(fam)), ATLAS_GENRE_NONE);
    TEST_ASSERT_EQ(atlas_genre_vote(&map, NULL, fam, sizeof(fam)), ATLAS_GENRE_NONE);
    /* empate exacto 50 %: gana (mayoría simple ≥ mitad) solo si es la familia mayor */
    TEST_ASSERT_EQ(atlas_genre_vote(&map, "Genre: Pop\nsongs: 4\nGenre: Bolero\nsongs: 4\nOK\n", fam, sizeof(fam)),
                   ATLAS_GENRE_FAMILY);
    TEST_ASSERT_EQ_STR("pop", fam);
}

static void test_map_limits(void)
{
    AtlasGenreMap m = {0};
    char fam[32];

    /* familia no segura o línea sin patrones: se ignora sin romper */
    TEST_ASSERT_EQ(atlas_genre_map_parse(&m, "../x salsa\nsolo\nrock rock\n"), 0);
    TEST_ASSERT_EQ(atlas_genre_classify(&m, "salsa", fam, sizeof(fam)), ATLAS_GENRE_OTHER);
    TEST_ASSERT_EQ(atlas_genre_classify(&m, "rock", fam, sizeof(fam)), ATLAS_GENRE_FAMILY);
    atlas_genre_map_free(&m);
    TEST_ASSERT_EQ(m.n, 0);
    /* las reglas del usuario se leen antes: la primera coincidencia manda */
    TEST_ASSERT_EQ(atlas_genre_map_parse(&m, "pop salsa\n"), 0);
    TEST_ASSERT_EQ(atlas_genre_map_parse(&m, MAP), 0);
    TEST_ASSERT_EQ(atlas_genre_classify(&m, "Salsa", fam, sizeof(fam)), ATLAS_GENRE_FAMILY);
    TEST_ASSERT_EQ_STR("pop", fam);
    atlas_genre_map_free(&m);
}

static void test_factory_map(void)
{
    /* el mapa de fábrica del repositorio se carga y clasifica lo esencial */
    AtlasGenreMap m = {0};
    char fam[32];
    char *txt = atlas_read_file("rules/genres.map", 1 << 20);

    TEST_ASSERT_NOT_NULL(txt);
    if (!txt)
        return;
    TEST_ASSERT_EQ(atlas_genre_map_parse(&m, txt), 0);
    free(txt);
    TEST_ASSERT_EQ(atlas_genre_classify(&m, "Salsa", fam, sizeof(fam)), ATLAS_GENRE_FAMILY);
    TEST_ASSERT_EQ_STR("salsa", fam);
    TEST_ASSERT_EQ(atlas_genre_classify(&m, "Merengue", fam, sizeof(fam)), ATLAS_GENRE_FAMILY);
    TEST_ASSERT_EQ_STR("tropical", fam);
    TEST_ASSERT_EQ(atlas_genre_classify(&m, "Bachata", fam, sizeof(fam)), ATLAS_GENRE_FAMILY);
    TEST_ASSERT_EQ_STR("tropical", fam);
    TEST_ASSERT_EQ(atlas_genre_classify(&m, "Reggaeton", fam, sizeof(fam)), ATLAS_GENRE_FAMILY);
    TEST_ASSERT_EQ_STR("urbano", fam);
    TEST_ASSERT_EQ(atlas_genre_classify(&m, "Industrial Metal", fam, sizeof(fam)), ATLAS_GENRE_FAMILY);
    TEST_ASSERT_EQ_STR("rock", fam);
    TEST_ASSERT_EQ(atlas_genre_classify(&m, "Pop", fam, sizeof(fam)), ATLAS_GENRE_FAMILY);
    TEST_ASSERT_EQ_STR("pop", fam);
    TEST_ASSERT_EQ(atlas_genre_classify(&m, "Trance", fam, sizeof(fam)), ATLAS_GENRE_FAMILY);
    TEST_ASSERT_EQ_STR("electronica", fam);
    TEST_ASSERT_EQ(atlas_genre_classify(&m, "Latin", fam, sizeof(fam)), ATLAS_GENRE_NONE);
    TEST_ASSERT_EQ(atlas_genre_classify(&m, "Www.FlowHoT.NeT", fam, sizeof(fam)), ATLAS_GENRE_NONE);
    TEST_ASSERT_EQ(atlas_genre_classify(&m, "BlackLionMusic.Com", fam, sizeof(fam)), ATLAS_GENRE_NONE);
    TEST_ASSERT_EQ(atlas_genre_from_path(&m, "MUSIC/The Pro/Reggaeton/a.mp3", fam, sizeof(fam)),
                   ATLAS_GENRE_FAMILY);
    TEST_ASSERT_EQ_STR("urbano", fam);
    TEST_ASSERT_EQ(atlas_genre_from_path(&m, "MUSIC/The Pro/Baladas/a.mp3", fam, sizeof(fam)),
                   ATLAS_GENRE_FAMILY);
    TEST_ASSERT_EQ_STR("pop", fam);
    TEST_ASSERT_EQ(atlas_genre_from_path(&m, "x/Super Castlevania-000.spc", fam, sizeof(fam)),
                   ATLAS_GENRE_FAMILY);
    TEST_ASSERT_EQ_STR("retro16", fam);
    /* nombres que contienen «salsa» o «mambo» pero son otra cosa */
    TEST_ASSERT_EQ(atlas_genre_classify(&m, "Salsa y tropical", fam, sizeof(fam)), ATLAS_GENRE_FAMILY);
    TEST_ASSERT_EQ_STR("tropical", fam);
    TEST_ASSERT_EQ(atlas_genre_from_path(&m, "Mambo De Calle/El Alfa - x.mp3", fam, sizeof(fam)),
                   ATLAS_GENRE_FAMILY);
    TEST_ASSERT_EQ_STR("urbano", fam);
    TEST_ASSERT_EQ(atlas_genre_classify(&m, "Mambo", fam, sizeof(fam)), ATLAS_GENRE_FAMILY);
    TEST_ASSERT_EQ_STR("salsa", fam);
    TEST_ASSERT_EQ(atlas_genre_from_path(&m, "Baladad Y Bolero/a.mp3", fam, sizeof(fam)), ATLAS_GENRE_FAMILY);
    TEST_ASSERT_EQ_STR("pop", fam);
    /* «Blues» no es ninguna de nuestras familias, pero sí informa */
    TEST_ASSERT_EQ(atlas_genre_classify(&m, "Blues", fam, sizeof(fam)), ATLAS_GENRE_OTHER);
    atlas_genre_map_free(&m);
}

int main(void)
{
    TEST_ASSERT_EQ(atlas_genre_map_parse(&map, MAP), 0);
    test_normalize();
    test_classify();
    test_path();
    test_vote();
    test_map_limits();
    test_factory_map();
    atlas_genre_map_free(&map);
    return test_summary();
}
