/* Corrección de sala y de auriculares (AutoEq): textos, curvas, índice y búsqueda. */
#include <math.h>

#include "test_common.h"

#include "atlas.h"
#include "atlas_eq.h"
#include "atlas_tune.h"

#define NEAR(a, b, tol) (fabs((a) - (b)) <= (tol))

static void test_room(void)
{
    AtlasTuneCorrection c;
    char buf[256];

    memset(&c, 0, sizeof(c));
    TEST_ASSERT_EQ(atlas_tune_room_parse("63:-4 100:-3.5", &c), 0);
    TEST_ASSERT_EQ_INT(2, c.ncuts);
    TEST_ASSERT(NEAR(c.cut_hz[0], 63.0, 1e-9) && NEAR(c.cut_db[1], -3.5, 1e-9));
    atlas_tune_room_format(&c, buf, sizeof(buf));
    TEST_ASSERT_EQ_STR("63:-4 100:-3.5", buf);
    /* comas y espacios de más también valen */
    TEST_ASSERT_EQ(atlas_tune_room_parse("  50:-6, 80:-2  ", &c), 0);
    TEST_ASSERT_EQ_INT(2, c.ncuts);

    /* vacío u "off" = sin cortes */
    TEST_ASSERT_EQ(atlas_tune_room_parse("", &c), 0);
    TEST_ASSERT_EQ_INT(0, c.ncuts);
    TEST_ASSERT_EQ(atlas_tune_room_parse(" off ", &c), 0);
    TEST_ASSERT_EQ_INT(0, c.ncuts);
    TEST_ASSERT_EQ(atlas_tune_room_parse(NULL, &c), 0);
    atlas_tune_room_format(&c, buf, sizeof(buf));
    TEST_ASSERT_EQ_STR("", buf);

    /* fuera de rango, subidas, repetidos o mal escritos: se rechaza todo */
    TEST_ASSERT_EQ(atlas_tune_room_parse("63:+3", &c), -1);      /* solo cortes */
    TEST_ASSERT_EQ_INT(0, c.ncuts);
    TEST_ASSERT_EQ(atlas_tune_room_parse("63:-12", &c), -1);     /* demasiado hondo */
    TEST_ASSERT_EQ(atlas_tune_room_parse("10:-4", &c), -1);      /* por debajo de 20 Hz */
    TEST_ASSERT_EQ(atlas_tune_room_parse("500:-4", &c), -1);     /* no es un grave */
    TEST_ASSERT_EQ(atlas_tune_room_parse("63:-4 63.4:-2", &c), -1);
    TEST_ASSERT_EQ(atlas_tune_room_parse("63", &c), -1);
    TEST_ASSERT_EQ(atlas_tune_room_parse("63:-4x", &c), -1);
    TEST_ASSERT_EQ(atlas_tune_room_parse("abc:-4", &c), -1);
    TEST_ASSERT_EQ(atlas_tune_room_parse("30:-1 40:-1 50:-1 60:-1 70:-1 80:-1 90:-1 100:-1 110:-1", &c), -1);
}

static void test_balance(void)
{
    double v = 99.0;

    TEST_ASSERT_EQ(atlas_tune_balance_parse("-7.25", &v), 0);
    TEST_ASSERT(NEAR(v, -7.3, 1e-9) || NEAR(v, -7.2, 1e-9));
    TEST_ASSERT_EQ(atlas_tune_balance_parse("80", &v), 0);      /* se recorta */
    TEST_ASSERT(NEAR(v, ATLAS_TUNE_BALANCE_MAX, 1e-9));
    TEST_ASSERT_EQ(atlas_tune_balance_parse("-80", &v), 0);
    TEST_ASSERT(NEAR(v, -ATLAS_TUNE_BALANCE_MAX, 1e-9));
    TEST_ASSERT_EQ(atlas_tune_balance_parse("", &v), 0);
    TEST_ASSERT(NEAR(v, 0.0, 1e-9));
    TEST_ASSERT_EQ(atlas_tune_balance_parse("izq", &v), -1);
    TEST_ASSERT_EQ(atlas_tune_balance_parse("5 dB", &v), -1);
    TEST_ASSERT_EQ(atlas_tune_balance_parse("nan", &v), -1);
}

static void test_graphic(void)
{
    double hz[8], db[8], hz2[8], db2[8];
    char buf[256];
    int n;

    n = atlas_tune_graphic_parse("# comentario\nGraphicEQ: 20 -0.2; 100 -3.5; 1000 0.0; 10000 2.5\n", hz, db, 8);
    TEST_ASSERT_EQ_INT(4, n);
    TEST_ASSERT(NEAR(hz[1], 100.0, 1e-9) && NEAR(db[1], -3.5, 1e-9));
    /* ida y vuelta por texto */
    TEST_ASSERT_EQ(atlas_tune_graphic_format(hz, db, n, buf, sizeof(buf)), 0);
    TEST_ASSERT_EQ_INT(4, atlas_tune_graphic_parse(buf, hz2, db2, 8));
    TEST_ASSERT(NEAR(db2[3], 2.5, 1e-9));
    TEST_ASSERT_EQ(atlas_tune_graphic_format(hz, db, n, buf, 10), -1);   /* no cabe */

    TEST_ASSERT_EQ(atlas_tune_graphic_parse("Preamp: -6 dB", hz, db, 8), -1);
    TEST_ASSERT_EQ(atlas_tune_graphic_parse("GraphicEQ: 100 1; 50 2", hz, db, 8), -1);   /* desordenada */
    TEST_ASSERT_EQ(atlas_tune_graphic_parse("GraphicEQ: 100 1", hz, db, 8), -1);         /* un punto */
    TEST_ASSERT_EQ(atlas_tune_graphic_parse("GraphicEQ: 100 99; 200 1", hz, db, 8), -1); /* absurda */
    TEST_ASSERT_EQ(atlas_tune_graphic_parse("GraphicEQ: 1 0; 2 0; 3 0", hz, db, 2), -1); /* demasiados */
    TEST_ASSERT_EQ(atlas_tune_graphic_parse(NULL, hz, db, 8), -1);
}

static void test_curves(void)
{
    double h1[3] = { 100.0, 1000.0, 10000.0 }, d1[3] = { 0.0, 2.0, 4.0 };
    double h2[2] = { 100.0, 10000.0 }, d2[2] = { 2.0, 2.0 };
    const double *hz[2] = { h1, h2 }, *db[2] = { d1, d2 };
    int n[2] = { 3, 2 };
    double avg[3], flat[3] = { 3.0, 3.0, 3.0 };

    /* interpolación logarítmica y extremos */
    TEST_ASSERT(NEAR(atlas_tune_curve_at(h1, d1, 3, sqrt(100.0 * 1000.0)), 1.0, 1e-9));
    TEST_ASSERT(NEAR(atlas_tune_curve_at(h1, d1, 3, 20.0), 0.0, 1e-9));
    TEST_ASSERT(NEAR(atlas_tune_curve_at(h1, d1, 3, 20000.0), 4.0, 1e-9));
    TEST_ASSERT(NEAR(atlas_tune_curve_at(h1, d1, 0, 500.0), 0.0, 1e-9));

    /* promedio sobre la rejilla de la primera */
    atlas_tune_average(hz, db, n, 2, avg);
    TEST_ASSERT(NEAR(avg[0], 1.0, 1e-9) && NEAR(avg[1], 2.0, 1e-9) && NEAR(avg[2], 3.0, 1e-9));

    /* normalizar centra en 0 dB */
    atlas_tune_normalize(h1, flat, 3);
    TEST_ASSERT(NEAR(flat[0], 0.0, 1e-9) && NEAR(flat[2], 0.0, 1e-9));
    atlas_tune_normalize(h1, d1, 3);
    TEST_ASSERT(NEAR(d1[1], 0.0, 0.05));   /* la curva es simétrica en escala log */
}

static void test_at(void)
{
    AtlasTuneCorrection c;

    memset(&c, 0, sizeof(c));
    TEST_ASSERT(!atlas_tune_active(&c));
    TEST_ASSERT(!atlas_tune_active(NULL));
    TEST_ASSERT(NEAR(atlas_tune_at(NULL, 100.0), 0.0, 1e-12));
    TEST_ASSERT(NEAR(atlas_tune_at(&c, 100.0), 0.0, 1e-12));

    atlas_tune_room_parse("63:-4", &c);
    TEST_ASSERT(atlas_tune_active(&c));
    /* en el centro del corte, el corte entero; lejos, nada */
    TEST_ASSERT(NEAR(atlas_tune_at(&c, 63.0), -4.0, 1e-6));
    TEST_ASSERT(fabs(atlas_tune_at(&c, 1000.0)) < 0.05);
    /* media octava al lado ya se nota menos */
    TEST_ASSERT(atlas_tune_at(&c, 89.0) > -2.5 && atlas_tune_at(&c, 89.0) < 0.0);

    memset(&c, 0, sizeof(c));
    c.balance = 0.01;   /* tan poco que no cuenta */
    TEST_ASSERT(!atlas_tune_active(&c));
    c.balance = -5.0;
    TEST_ASSERT(atlas_tune_active(&c));
}

static void test_index(void)
{
    AtlasTuneEntry e;

    TEST_ASSERT_EQ(atlas_tune_index_line("- [Sennheiser HD 600](./oratory1990/over-ear/Sennheiser%20HD%20600) "
                                         "by oratory1990", &e), 0);
    TEST_ASSERT_EQ_STR("Sennheiser HD 600", e.name);
    TEST_ASSERT_EQ_STR("oratory1990/over-ear/Sennheiser%20HD%20600", e.path);
    TEST_ASSERT_EQ_STR("oratory1990", e.source);
    /* fuente con espacios y equipo de medida; paréntesis en el nombre y la ruta */
    TEST_ASSERT_EQ(atlas_tune_index_line("- [1MORE Aero (ANC Off)](./HypetheSonics/GRAS%20RA0045%20in-ear/"
                                         "1MORE%20Aero%20(ANC%20Off)) by HypetheSonics on GRAS RA0045", &e), 0);
    TEST_ASSERT_EQ_STR("1MORE Aero (ANC Off)", e.name);
    TEST_ASSERT_EQ_STR("HypetheSonics/GRAS%20RA0045%20in-ear/1MORE%20Aero%20(ANC%20Off)", e.path);
    TEST_ASSERT_EQ_STR("HypetheSonics", e.source);
    TEST_ASSERT_EQ(atlas_tune_index_line("- [X](./Super%20Review/over-ear/X) by Super Review\r", &e), 0);
    TEST_ASSERT_EQ_STR("Super Review", e.source);

    /* cabeceras, rutas raras o que salen de results/ */
    TEST_ASSERT_EQ(atlas_tune_index_line("# Index", &e), -1);
    TEST_ASSERT_EQ(atlas_tune_index_line("- [X](./a b/X) by Y", &e), -1);
    TEST_ASSERT_EQ(atlas_tune_index_line("- [X](./../../X) by Y", &e), -1);
    TEST_ASSERT_EQ(atlas_tune_index_line("- [X](./a/X?q=1) by Y", &e), -1);
    TEST_ASSERT_EQ(atlas_tune_index_line("- [X](./a/X)", &e), -1);
}

static void test_score(void)
{
    int exact = atlas_tune_name_score("sennheiser hd 600", "Sennheiser HD 600");
    int compact = atlas_tune_name_score("hd600", "Sennheiser HD 600");
    int longer = atlas_tune_name_score("hd600", "Sennheiser HD 600 (2020)");
    int typo = atlas_tune_name_score("sennhieser hd 600", "Sennheiser HD 600");

    TEST_ASSERT_EQ_INT(1000, exact);
    TEST_ASSERT_EQ_INT(1000, atlas_tune_name_score("Sennheiser-HD600", "Sennheiser HD 600"));
    TEST_ASSERT(compact > 0 && compact < exact);
    TEST_ASSERT(longer > 0 && longer < compact);   /* el nombre justo antes que la variante */
    TEST_ASSERT(typo > 0 && typo < compact);
    /* "hd600" está dentro de "ah-d600", pero cruzando palabras: va detrás */
    TEST_ASSERT(atlas_tune_name_score("hd600", "Denon AH-D600") > 0);
    TEST_ASSERT(atlas_tune_name_score("hd600", "Denon AH-D600") < longer);
    /* números distintos no se confunden; nada parecido = 0 */
    TEST_ASSERT_EQ_INT(0, atlas_tune_name_score("hd 650", "Sennheiser HD 600"));
    TEST_ASSERT_EQ_INT(0, atlas_tune_name_score("airpods", "Sennheiser HD 600"));
    TEST_ASSERT_EQ_INT(0, atlas_tune_name_score("", "Sennheiser HD 600"));
    TEST_ASSERT_EQ_INT(0, atlas_tune_name_score("--", "Sennheiser HD 600"));
    TEST_ASSERT_EQ_INT(0, atlas_tune_name_score(NULL, "x"));

    TEST_ASSERT(atlas_tune_source_rank("oratory1990") < atlas_tune_source_rank("crinacle"));
    TEST_ASSERT(atlas_tune_source_rank("Rtings") < atlas_tune_source_rank("Kuulokenurkka"));
    TEST_ASSERT_EQ_INT(atlas_tune_source_rank("rtings"), atlas_tune_source_rank("Rtings"));
}

static void test_bass(void)
{
    const char *on = "{\"output\":{\"plugins_order\":[\"bass_loudness#0\",\"equalizer#0\"],"
                     "\"bass_loudness#0\":{\"bypass\":false},\"equalizer#0\":{}}}";
    const char *off = "{\"output\":{\"plugins_order\":[\"bass_enhancer#0\"],\"bass_enhancer#0\":{\"bypass\":true}}}";
    const char *enh = "{\"output\":{\"plugins_order\":[\"bass_enhancer#1\"],\"bass_enhancer#1\":{}}}";
    const char *none = "{\"output\":{\"plugins_order\":[\"equalizer#0\"],\"equalizer#0\":{}}}";
    char what[64];

    TEST_ASSERT_EQ_INT(1, atlas_tune_bass_stacked("on", on, what, sizeof(what)));
    TEST_ASSERT_EQ_STR("Bass Loudness", what);
    TEST_ASSERT_EQ_INT(1, atlas_tune_bass_stacked("on", enh, what, sizeof(what)));
    TEST_ASSERT_EQ_STR("Bass Enhancer", what);
    /* X-Bass apagado, efecto en bypass, sin refuerzo o JSON roto: no */
    TEST_ASSERT_EQ_INT(0, atlas_tune_bass_stacked("off", on, what, sizeof(what)));
    TEST_ASSERT_EQ_INT(0, atlas_tune_bass_stacked("on", off, what, sizeof(what)));
    TEST_ASSERT_EQ_INT(0, atlas_tune_bass_stacked("on", none, what, sizeof(what)));
    TEST_ASSERT_EQ_INT(0, atlas_tune_bass_stacked("on", "{roto", what, sizeof(what)));
    TEST_ASSERT_EQ_INT(0, atlas_tune_bass_stacked("on", NULL, what, sizeof(what)));
    TEST_ASSERT_EQ_INT(0, atlas_tune_bass_stacked(NULL, on, what, sizeof(what)));
    TEST_ASSERT_EQ_STR("", what);
}

static void test_bass_management(void)
{
    char w[200];

    TEST_ASSERT_EQ_INT(120, atlas_tune_xover_hz(11));
    TEST_ASSERT_EQ_INT(510, atlas_tune_xover_hz(50));
    /* X-Bass: el driver lo apaga con altavoces 5.1 */
    TEST_ASSERT_EQ_INT(0, atlas_tune_xbass_effective("on", "Speakers", "5.1"));
    TEST_ASSERT_EQ_INT(1, atlas_tune_xbass_effective("on", "Headphone", "5.1"));
    TEST_ASSERT_EQ_INT(1, atlas_tune_xbass_effective("on", "Speakers", "2.0"));
    TEST_ASSERT_EQ_INT(0, atlas_tune_xbass_effective("off", "Headphone", "2.0"));
    TEST_ASSERT_EQ_INT(0, atlas_tune_xbass_effective(NULL, "Headphone", "2.0"));
    /* recomendado para X-530 */
    TEST_ASSERT_EQ_INT(0, atlas_tune_bass_management("Speakers", "5.1", "off", "on", 11, 11, w, sizeof(w)));
    TEST_ASSERT_EQ_STR("", w);
    /* lo que tenía el usuario: frontales full-range y crossover 510 Hz */
    TEST_ASSERT_EQ_INT(1, atlas_tune_bass_management("Speakers", "5.1", "on", "on", 50, 21, w, sizeof(w)));
    TEST_ASSERT(strstr(w, "full-range") != NULL);
    TEST_ASSERT_EQ_INT(1, atlas_tune_bass_management("Speakers", "5.1", "off", "off", 11, 11, w, sizeof(w)));
    TEST_ASSERT(strstr(w, "apagada") != NULL);
    TEST_ASSERT_EQ_INT(1, atlas_tune_bass_management("Speakers", "5.1", "off", "on", 50, 50, w, sizeof(w)));
    TEST_ASSERT(strstr(w, "510 Hz") != NULL);
    TEST_ASSERT_EQ_INT(1, atlas_tune_bass_management("Speakers", "5.1", "off", "on", 11, 7, w, sizeof(w)));
    TEST_ASSERT(strstr(w, "80 Hz") != NULL);
    /* no aplica: auriculares o sin LFE */
    TEST_ASSERT_EQ_INT(0, atlas_tune_bass_management("Headphone", "5.1", "on", "off", 50, 1, w, sizeof(w)));
    TEST_ASSERT_EQ_INT(0, atlas_tune_bass_management("Speakers", "2.0", "on", "off", 50, 1, w, sizeof(w)));
}

static void test_header(void)
{
    const char *t = "# Atlas\n# modelo: Razer X \n# fuentes: a, b\nGraphicEQ: 20 1; 100 2\n# modelo: no\n";
    char v[64];

    TEST_ASSERT_EQ_INT(0, atlas_tune_header(t, "fuentes", v, sizeof(v)));
    TEST_ASSERT_EQ_STR("a, b", v);
    TEST_ASSERT_EQ_INT(-1, atlas_tune_header(t, "otro", v, sizeof(v)));
    TEST_ASSERT_EQ_STR("", v);
    /* solo cuenta la cabecera */
    TEST_ASSERT_EQ_INT(-1, atlas_tune_header("GraphicEQ: 20 1; 100 2\n# modelo: no\n", "modelo", v, sizeof(v)));
    TEST_ASSERT_EQ_INT(-1, atlas_tune_header(NULL, "modelo", v, sizeof(v)));
}

/* Las correcciones incluidas con Atlas: legibles, centradas y sin excesos. */
static void test_shipped(void)
{
    static const char *files[] = { "razer-blackshark-v2-x", "genericos-diadema", "genericos-in-ear" };
    size_t i;

    for (i = 0; i < sizeof(files) / sizeof(files[0]); i++) {
        double hz[ATLAS_TUNE_MAX_POINTS], db[ATLAS_TUNE_MAX_POINTS];
        char path[160], name[128], *txt;
        int n, k;
        snprintf(path, sizeof(path), "presets/eq/auriculares/%s.txt", files[i]);
        txt = atlas_read_file(path, 1 << 20);
        TEST_ASSERT_NOT_NULL(txt);
        TEST_ASSERT_EQ_INT(0, atlas_tune_header(txt, "modelo", name, sizeof(name)));
        n = atlas_tune_graphic_parse(txt, hz, db, ATLAS_TUNE_MAX_POINTS);
        TEST_ASSERT(n > 20);
        for (k = 0; k < n; k++)
            TEST_ASSERT(fabs(db[k]) <= 12.0);
        free(txt);
    }
}

int main(void)
{
    test_header();
    test_shipped();
    test_room();
    test_balance();
    test_graphic();
    test_curves();
    test_at();
    test_index();
    test_score();
    test_bass();
    test_bass_management();
    return test_summary();
}
