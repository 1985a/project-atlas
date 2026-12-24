/* Asistente de altavoces 5.1: ruido por altavoz, barrido de graves y niveles. */
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <json-glib/json-glib.h>

#include "atlas.h"
#include "atlas_i18n.h"
#include "atlas_base.h"
#include "atlas_dsp.h"
#include "atlas_output.h"
#include "atlas_speakers.h"

#define SPK_RAMP_S 0.05
#define SPK_NOISE_DBFS -24.0     /* cómodo y suficiente para comparar a oído */
#define SPK_SWEEP_DBFS -18.0
#define SPK_DEFAULT_S 3
#define SPK_MAX_S 10
#define SPK_SWEEP_S 8

static const char *const ch_names[ATLAS_SPK_CHANNELS] = { "fl", "fr", "fc", "lfe", "rl", "rr" };
static const char *const ch_labels[ATLAS_SPK_CHANNELS] = {
    N_("frontal izquierdo"), N_("frontal derecho"), N_("central"), N_("subwoofer"), N_("trasero izquierdo"),
    N_("trasero derecho")
};

int atlas_spk_channel(const char *name)
{
    int i;
    for (i = 0; name && i < ATLAS_SPK_CHANNELS; i++)
        if (!strcmp(name, ch_names[i]))
            return i;
    return -1;
}

const char *atlas_spk_channel_label(int ch)
{
    return ch >= 0 && ch < ATLAS_SPK_CHANNELS ? _(ch_labels[ch]) : "";
}

const char *atlas_spk_group_control(const char *group)
{
    if (!group)
        return NULL;
    if (!strcmp(group, "rear"))
        return "Surround";
    if (!strcmp(group, "center"))
        return "Center";
    if (!strcmp(group, "lfe"))
        return "LFE";
    return NULL;
}

int atlas_spk_parse_db(const char *out, double *db)
{
    const char *p = out;

    while (p && (p = strchr(p, '['))) {
        char *end;
        double v = strtod(p + 1, &end);
        if (end != p + 1 && !strncmp(end, "dB]", 3)) {
            *db = v;
            return 0;
        }
        p++;
    }
    return -1;
}

/* ============================================================ señales */

typedef struct {
    double b0, b1, b2, a1, a2, z1, z2;
} Biquad;

/* RBJ: paso alto (hp = 1) o paso bajo, Q = 0,707 */
static void biquad_init(Biquad *f, double hz, int hp)
{
    double w = 2.0 * M_PI * hz / ATLAS_SPK_RATE, c = cos(w), al = sin(w) / (2.0 * M_SQRT1_2), a0 = 1.0 + al;

    memset(f, 0, sizeof(*f));
    if (hp) {
        f->b0 = (1.0 + c) / 2.0 / a0;
        f->b1 = -(1.0 + c) / a0;
    } else {
        f->b0 = (1.0 - c) / 2.0 / a0;
        f->b1 = (1.0 - c) / a0;
    }
    f->b2 = f->b0;
    f->a1 = -2.0 * c / a0;
    f->a2 = (1.0 - al) / a0;
}

static double biquad_run(Biquad *f, double x)
{
    double y = f->b0 * x + f->z1;
    f->z1 = f->b1 * x - f->a1 * y + f->z2;
    f->z2 = f->b2 * x - f->a2 * y;
    return y;
}

static double ramp(int i, int frames)
{
    int r = (int)(SPK_RAMP_S * ATLAS_SPK_RATE);
    if (i < r)
        return (double)i / r;
    if (i > frames - r)
        return (double)(frames - i) / r;
    return 1.0;
}

static short to_s16(double v)
{
    if (v > 1.0)
        v = 1.0;
    if (v < -1.0)
        v = -1.0;
    return (short)lrint(v * 32767.0);
}

void atlas_spk_noise(short *buf, int frames, int ch, double lo_hz, double hi_hz, double rms_dbfs, unsigned seed)
{
    double *tmp, b0 = 0, b1 = 0, b2 = 0, sum = 0.0, gain;
    unsigned x = seed ? seed : 2463534242u;
    Biquad hp[2], lp[2];
    int i, k;

    memset(buf, 0, sizeof(short) * (size_t)frames * ATLAS_SPK_CHANNELS);
    if (ch < 0 || ch >= ATLAS_SPK_CHANNELS || frames <= 0 || !(tmp = malloc(sizeof(double) * (size_t)frames)))
        return;
    for (k = 0; k < 2; k++) {
        biquad_init(&hp[k], lo_hz, 1);
        biquad_init(&lp[k], hi_hz, 0);
    }
    for (i = 0; i < frames; i++) {
        double w, p;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        w = (double)x / 4294967295.0 * 2.0 - 1.0;
        /* rosa (filtro «economy» de Paul Kellet) */
        b0 = 0.99765 * b0 + w * 0.0990460;
        b1 = 0.96300 * b1 + w * 0.2965164;
        b2 = 0.57000 * b2 + w * 1.0526913;
        p = b0 + b1 + b2 + w * 0.1848;
        for (k = 0; k < 2; k++)
            p = biquad_run(&lp[k], biquad_run(&hp[k], p));
        tmp[i] = p;
        sum += p * p;
    }
    gain = sum > 0.0 ? pow(10.0, rms_dbfs / 20.0) / sqrt(sum / frames) : 0.0;
    for (i = 0; i < frames; i++)
        buf[(size_t)i * ATLAS_SPK_CHANNELS + ch] = to_s16(tmp[i] * gain * ramp(i, frames));
    free(tmp);
}

void atlas_spk_sweep(short *buf, int frames, unsigned mask, double f0, double f1, double peak_dbfs)
{
    double amp = pow(10.0, peak_dbfs / 20.0), T = (double)frames / ATLAS_SPK_RATE, k = log(f1 / f0);
    int i, c;

    memset(buf, 0, sizeof(short) * (size_t)frames * ATLAS_SPK_CHANNELS);
    for (i = 0; i < frames; i++) {
        double t = (double)i / ATLAS_SPK_RATE;
        /* fase de un barrido exponencial: 2π f0 T/k (e^(k t/T) - 1) */
        double v = amp * sin(2.0 * M_PI * f0 * T / k * (exp(k * t / T) - 1.0)) * ramp(i, frames);
        for (c = 0; c < ATLAS_SPK_CHANNELS; c++)
            if (mask & (1u << c))
                buf[(size_t)i * ATLAS_SPK_CHANNELS + c] = to_s16(v);
    }
}

/* ========================================================= tarjeta */

/* Sink 5.1 de la tarjeta del DSP (la salida real, no EasyEffects). */
static int card_sink(char *out, size_t n)
{
    char *json = NULL, want[16], hw_id[64], hw_dir[PATH_MAX];
    JsonParser *p;
    int card = -1, found = -1;
    guint i;

    out[0] = '\0';
    if (atlas_dsp_target(&card, hw_id, sizeof(hw_id), hw_dir, sizeof(hw_dir)) != 0 || card < 0)
        return -1;
    snprintf(want, sizeof(want), "%d", card);
    if (atlas_runl(&json, 4000, "pactl", "-f", "json", "list", "sinks", NULL) != 0) {
        free(json);
        return -1;
    }
    p = json_parser_new();
    if (json_parser_load_from_data(p, json, -1, NULL) && JSON_NODE_HOLDS_ARRAY(json_parser_get_root(p))) {
        JsonArray *a = json_node_get_array(json_parser_get_root(p));
        for (i = 0; i < json_array_get_length(a) && found < 0; i++) {
            JsonObject *o = json_array_get_object_element(a, i);
            JsonObject *pr = json_object_has_member(o, "properties") ? json_object_get_object_member(o, "properties")
                                                                     : NULL;
            const char *c = pr && json_object_has_member(pr, "alsa.card")
                                ? json_object_get_string_member(pr, "alsa.card") : "";
            const char *name = json_object_has_member(o, "name") ? json_object_get_string_member(o, "name") : "";
            if (c && !strcmp(c, want) && strstr(name, "surround-51")) {
                snprintf(out, n, "%s", name);
                found = 0;
            }
        }
    }
    g_object_unref(p);
    free(json);
    return found;
}

static int play(const short *buf, int frames)
{
    char path[PATH_MAX], sink[256], target[300];
    FILE *f;
    int rc;

    if (atlas_output_mode() == ATLAS_OUT_HEADPHONES) {
        fprintf(stderr, _("Estás en auriculares: pasa a los altavoces para probarlos.\n"));
        return -1;
    }
    if (card_sink(sink, sizeof(sink)) != 0) {
        fprintf(stderr, _("No encuentro la salida 5.1 de la tarjeta.\n"));
        return -1;
    }
    atlas_mkdirs(atlas_state_dir());
    snprintf(path, sizeof(path), "%s/speakers-test.raw", atlas_state_dir());
    if (!(f = fopen(path, "wb")))
        return -1;
    rc = fwrite(buf, sizeof(short) * ATLAS_SPK_CHANNELS, (size_t)frames, f) == (size_t)frames ? 0 : -1;
    if (fclose(f) != 0 || rc != 0) {
        unlink(path);
        return -1;
    }
    snprintf(target, sizeof(target), "--target=%s", sink);
    /* node.dont-move: EasyEffects no se lo lleva (lo mezclaría a estéreo);
     * «Atlas test tone»: el modo automático no lo cuenta como algo que suena */
    rc = atlas_runl(NULL, (SPK_MAX_S + 5) * 1000, "pw-play", "--raw", "--format=s16", "--rate=48000",
                    "--channels=6", "--channel-map=FL,FR,FC,LFE,RL,RR", target,
                    "--properties={ node.dont-move = true media.name = \"Atlas test tone\" "
                    "node.description = \"Atlas: prueba de altavoces\" }",
                    path, NULL);
    unlink(path);
    return rc == 0 ? 0 : -1;
}

static int card_index(void)
{
    char hw_id[64], hw_dir[PATH_MAX];
    int card = -1;
    if (atlas_dsp_target(&card, hw_id, sizeof(hw_id), hw_dir, sizeof(hw_dir)) != 0)
        return -1;
    return card;
}

static int control_db(int card, const char *control, double *db)
{
    char c[16], *out = NULL;
    int rc;

    snprintf(c, sizeof(c), "%d", card);
    rc = atlas_runl(&out, 3000, "amixer", "-c", c, "sget", control, NULL) == 0 && out ? atlas_spk_parse_db(out, db)
                                                                                       : -1;
    free(out);
    return rc;
}

static int set_control_db(int card, const char *control, double db)
{
    char c[16], v[32];
    snprintf(c, sizeof(c), "%d", card);
    snprintf(v, sizeof(v), "%.1fdB", db);
    return atlas_runl(NULL, 3000, "amixer", "-q", "-c", c, "--", "sset", control, v, NULL) == 0 ? 0 : -1;
}

/* ========================================================== comando */

static int cmd_level(int argc, char **argv)
{
    static const char *const groups[] = { "rear", "center", "lfe", NULL };
    static const char *const labels[] = { N_("Traseros"), N_("Central"), N_("Subwoofer"), NULL };
    int card = card_index(), i;
    double front;

    if (card < 0 || control_db(card, "Front", &front) != 0) {
        fprintf(stderr, _("Esta tarjeta no tiene niveles por altavoz (Front/Surround/Center/LFE).\n"));
        return 1;
    }
    if (argc >= 2) {
        const char *ctl = atlas_spk_group_control(argv[0]);
        char *end;
        double rel = strtod(argv[1], &end), want, got;
        char *save[] = { "save" };
        if (!ctl || end == argv[1] || *end || rel < ATLAS_SPK_LEVEL_MIN || rel > ATLAS_SPK_LEVEL_MAX) {
            fprintf(stderr, _("Uso: audio-profile speakers level <rear|center|lfe> <dB %g..%g respecto a los frontales>\n"),
                    ATLAS_SPK_LEVEL_MIN, ATLAS_SPK_LEVEL_MAX);
            return 2;
        }
        want = front + rel;
        if (set_control_db(card, ctl, want) != 0)
            return 1;
        /* el control tiene un máximo: decir lo que quedó de verdad */
        if (control_db(card, ctl, &got) == 0 && fabs(got - want) > 0.6)
            printf(_("Aviso: el control llega como mucho a %+.1f dB respecto a los frontales.\n"), got - front);
        /* que forme parte de tu base de volumen (si no, el daemon lo devolvería) */
        if (atlas_cmd_base(1, save) != 0)
            return 1;
    }
    if (atlas_json_mode) {
        JsonBuilder *b = json_builder_new();
        json_builder_begin_object(b);
        atlas_json_kv_double(b, "front_db", front);
        for (i = 0; groups[i]; i++) {
            double v;
            if (control_db(card, atlas_spk_group_control(groups[i]), &v) == 0)
                atlas_json_kv_double(b, groups[i], round((v - front) * 10.0) / 10.0);
        }
        json_builder_end_object(b);
        atlas_json_print(b);
        return 0;
    }
    printf(_("Frontales  : %+.1f dB (referencia)\n"), front);
    for (i = 0; groups[i]; i++) {
        double v;
        if (control_db(card, atlas_spk_group_control(groups[i]), &v) == 0)
            printf(_("%-11s: %+.1f dB respecto a los frontales\n"), _(labels[i]), v - front);
    }
    return 0;
}

int atlas_cmd_speakers(int argc, char **argv)
{
    const char *sub = argc > 0 ? argv[0] : "";

    if (!strcmp(sub, "test") && argc > 1) {
        int secs = argc > 2 ? atoi(argv[2]) : SPK_DEFAULT_S, frames, ch, first, last, rc = 0;
        short *buf;
        if (secs < 1 || secs > SPK_MAX_S)
            secs = SPK_DEFAULT_S;
        if (strcmp(argv[1], "all") && atlas_spk_channel(argv[1]) < 0) {
            fprintf(stderr, _("Altavoz desconocido: usa fl, fr, fc, lfe, rl, rr o all.\n"));
            return 2;
        }
        first = strcmp(argv[1], "all") ? atlas_spk_channel(argv[1]) : 0;
        last = strcmp(argv[1], "all") ? first : ATLAS_SPK_CHANNELS - 1;
        frames = secs * ATLAS_SPK_RATE;
        if (!(buf = malloc(sizeof(short) * (size_t)frames * ATLAS_SPK_CHANNELS)))
            return 1;
        for (ch = first; ch <= last && rc == 0; ch++) {
            /* el subwoofer con graves; los demás con medios (500 Hz - 2 kHz):
             * así la redirección de graves no se mezcla en la comparación */
            if (ch == 3)
                atlas_spk_noise(buf, frames, ch, 30.0, 100.0, SPK_NOISE_DBFS, 1234u + ch);
            else
                atlas_spk_noise(buf, frames, ch, 500.0, 2000.0, SPK_NOISE_DBFS, 1234u + ch);
            if (!atlas_json_mode)
                printf(_("Sonando: %s\n"), atlas_spk_channel_label(ch));
            fflush(stdout);
            rc = play(buf, frames);
        }
        free(buf);
        return rc == 0 ? 0 : 1;
    }
    if (!strcmp(sub, "sweep")) {
        int frames = SPK_SWEEP_S * ATLAS_SPK_RATE, rc;
        short *buf = malloc(sizeof(short) * (size_t)frames * ATLAS_SPK_CHANNELS);
        if (!buf)
            return 1;
        /* frontales: la tarjeta manda al subwoofer lo que está por debajo
         * del cruce; si el paso es bueno, el tono no se hunde ni se dispara */
        atlas_spk_sweep(buf, frames, 0x3u, 40.0, 250.0, SPK_SWEEP_DBFS);
        if (!atlas_json_mode)
            puts(_("Barrido de 40 a 250 Hz por los frontales: debería sonar parejo al pasar de 120 Hz."));
        fflush(stdout);
        rc = play(buf, frames);
        free(buf);
        return rc == 0 ? 0 : 1;
    }
    if (!strcmp(sub, "level"))
        return cmd_level(argc - 1, argv + 1);
    fprintf(stderr, _("Uso: audio-profile speakers test <fl|fr|fc|lfe|rl|rr|all> [segundos]\n"
                    "     audio-profile speakers sweep\n"
                    "     audio-profile speakers level [rear|center|lfe <dB>]\n"));
    return 2;
}
