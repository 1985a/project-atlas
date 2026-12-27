/*
 * Sonido real en la salida y reinicio de la tarjeta (ver atlas_silence.h).
 */
#include <alsa/asoundlib.h>
#include <errno.h>
#include <glib.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "atlas.h"
#include "atlas_i18n.h"
#include "atlas_audio.h"
#include "atlas_probe.h"
#include "atlas_silence.h"

#define INAUDIBLE_PERCENT 10   /* escala cúbica: 10 % son -60 dB */
#define CAPTURE_RATE          48000
#define CAPTURE_CHANNELS      2
#define CAPTURE_CHUNK_FRAMES  1024
#define CAPTURE_BUFFER_US     500000
#define PASSIVE_CAPTURE_MS    600
#define TONE_CAPTURE_MS       1500   /* cubre el arranque de pw-cat + 1,2 s de tono */
#define TONE_SECONDS          1.2
#define TONE_FREQ_HZ          1000.0
#define TONE_GAIN             0.0003 /* ≈ -70 dBFS: Smart Volume lo sube ~28 dB y aun así no molesta */
#define MAX_CAPTURE_PCMS      16
#define CARD_RESET_COOLDOWN_S 600    /* tras un reinicio, el daemon no vuelve a pedirlo */
#define CARD_RETURN_SETTLE_MS 4000   /* el driver recarga el firmware del DSP */
#define PKEXEC_TIMEOUT_S      180

#ifndef ATLAS_CARD_RESET_HELPER
#define ATLAS_CARD_RESET_HELPER "/usr/local/libexec/atlas-card-reset"
#endif

/* =============================================================== puras */

void atlas_level_stats(const short *buf, size_t samples, AtlasLevelStats *st)
{
    size_t i;
    memset(st, 0, sizeof(*st));
    st->samples = samples;
    for (i = 0; buf && i < samples; i++) {
        int v = buf[i] < 0 ? -(int)buf[i] : buf[i];
        if (v) {
            st->nonzero++;
            if (v > st->peak)
                st->peak = v;
        }
    }
}

void atlas_level_merge(AtlasLevelStats *acc, const AtlasLevelStats *add)
{
    acc->samples += add->samples;
    acc->nonzero += add->nonzero;
    if (add->peak > acc->peak)
        acc->peak = add->peak;
}

double atlas_level_dbfs(int peak)
{
    if (peak <= 0)
        return ATLAS_DBFS_FLOOR;
    return 20.0 * log10((double)peak / 32768.0);
}

int atlas_loopback_info_matches(const char *info_text)
{
    const char *p;
    if (!info_text)
        return 0;
    /* solo el campo name/id, no cualquier mención en el texto */
    for (p = info_text; p && *p; p = strchr(p, '\n') ? strchr(p, '\n') + 1 : NULL) {
        if ((!strncmp(p, "name:", 5) || !strncmp(p, "id:", 3))) {
            const char *eol = strchr(p, '\n');
            size_t len = eol ? (size_t)(eol - p) : strlen(p);
            char line[256];
            snprintf(line, sizeof(line), "%.*s", (int)(len < sizeof(line) - 1 ? len : sizeof(line) - 1), p);
            if (strstr(line, "What U Hear"))
                return 1;
        }
    }
    return 0;
}

int atlas_pci_address_valid(const char *s)
{
    static const char pattern[] = "hhhh:hh:hh.h";
    size_t i;
    if (!s || strlen(s) != sizeof(pattern) - 1)
        return 0;
    for (i = 0; pattern[i]; i++) {
        char c = s[i];
        if (pattern[i] == 'h') {
            if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')))
                return 0;
        } else if (c != pattern[i]) {
            return 0;
        }
    }
    return s[11] <= '7';   /* función PCI 0-7 */
}

AtlasOutputVerdict atlas_output_verdict(const AtlasLevelStats *passive, int tone_played,
                                        const AtlasLevelStats *with_tone)
{
    int heard = (passive && passive->nonzero) || (tone_played && with_tone && with_tone->nonzero);
    if (heard)
        return ATLAS_OUT_SOUND;
    /* con la salida en mute o a 0 el silencio es lo esperado */
    return tone_played ? ATLAS_OUT_MUTE_CHIP : ATLAS_OUT_QUIET;
}

const char *atlas_output_verdict_name(AtlasOutputVerdict v)
{
    switch (v) {
    case ATLAS_OUT_SOUND:        return "sound";
    case ATLAS_OUT_MUTE_CHIP:    return "mute_chip";
    case ATLAS_OUT_QUIET:        return "quiet";
    case ATLAS_OUT_VOLUME_ZERO:  return "volume_zero";
    default:                     return "unmeasurable";
    }
}

/* ============================================================= sistema */

static const char *root_or(const char *env, const char *def)
{
    const char *r = getenv(env);
    return (r && *r) ? r : def;
}

int atlas_loopback_device(int card)
{
    char path[PATH_MAX];
    int dev;
    for (dev = 0; dev < MAX_CAPTURE_PCMS; dev++) {
        char *text;
        snprintf(path, sizeof(path), "%s/asound/card%d/pcm%dc/info", root_or("ATLAS_PROC_ROOT", "/proc"), card, dev);
        text = atlas_read_file(path, 4096);
        if (!text)
            continue;
        if (atlas_loopback_info_matches(text)) {
            free(text);
            return dev;
        }
        free(text);
    }
    return -1;
}

int atlas_card_pci_address(int card, char *out, size_t n)
{
    char link[PATH_MAX], target[PATH_MAX];
    const char *base;
    ssize_t l;

    out[0] = '\0';
    snprintf(link, sizeof(link), "%s/class/sound/card%d/device", root_or("ATLAS_SYS_ROOT", "/sys"), card);
    l = readlink(link, target, sizeof(target) - 1);
    if (l <= 0)
        return -1;
    target[l] = '\0';
    base = strrchr(target, '/');
    base = base ? base + 1 : target;
    if (!atlas_pci_address_valid(base))
        return -1;
    snprintf(out, n, "%s", base);
    return 0;
}

/* Abre la captura con hw_params a mano: con snd_pcm_set_params() (que
 * añade sus propios sw_params) el CA0132 devuelve EIO en la primera lectura. */
static int open_capture(snd_pcm_t **pcm, int card, int device)
{
    snd_pcm_hw_params_t *hw;
    unsigned rate = CAPTURE_RATE, buffer_us = CAPTURE_BUFFER_US;
    char dev[32];

    snprintf(dev, sizeof(dev), "hw:%d,%d", card, device);
    if (snd_pcm_open(pcm, dev, SND_PCM_STREAM_CAPTURE, 0) < 0)
        return -1;
    snd_pcm_hw_params_alloca(&hw);
    if (snd_pcm_hw_params_any(*pcm, hw) < 0 ||
        snd_pcm_hw_params_set_access(*pcm, hw, SND_PCM_ACCESS_RW_INTERLEAVED) < 0 ||
        snd_pcm_hw_params_set_format(*pcm, hw, SND_PCM_FORMAT_S16_LE) < 0 ||
        snd_pcm_hw_params_set_channels(*pcm, hw, CAPTURE_CHANNELS) < 0 ||
        snd_pcm_hw_params_set_rate_near(*pcm, hw, &rate, NULL) < 0 ||
        snd_pcm_hw_params_set_buffer_time_near(*pcm, hw, &buffer_us, NULL) < 0 ||
        snd_pcm_hw_params(*pcm, hw) < 0) {
        snd_pcm_close(*pcm);
        *pcm = NULL;
        return -1;
    }
    return 0;
}

/* Lee `ms` milisegundos de la captura What U Hear directamente del hardware:
 * PipeWire no la abre, así que no hay que pararlo para medir. */
static int capture_levels(int card, int device, int ms, AtlasLevelStats *st)
{
    snd_pcm_t *pcm = NULL;
    short buf[CAPTURE_CHUNK_FRAMES * CAPTURE_CHANNELS];
    long total = (long)CAPTURE_RATE * ms / 1000, got = 0;
    int rc = -1;

    memset(st, 0, sizeof(*st));
    if (open_capture(&pcm, card, device) != 0)
        return -1;
    while (got < total) {
        AtlasLevelStats part;
        snd_pcm_sframes_t want = total - got < CAPTURE_CHUNK_FRAMES ? total - got : CAPTURE_CHUNK_FRAMES;
        snd_pcm_sframes_t r = snd_pcm_readi(pcm, buf, (snd_pcm_uframes_t)want);
        if (r == -EPIPE || r == -ESTRPIPE) {
            if (snd_pcm_recover(pcm, (int)r, 1) < 0)
                goto out;
            continue;
        }
        if (r <= 0)
            goto out;
        atlas_level_stats(buf, (size_t)r * CAPTURE_CHANNELS, &part);
        atlas_level_merge(st, &part);
        got += r;
    }
    rc = 0;
out:
    snd_pcm_close(pcm);
    return rc;
}

/* Tono en un proceso hijo mientras este proceso escucha What U Hear. */
static int capture_with_tone(const char *sink, int card, int device, AtlasLevelStats *st)
{
    pid_t pid = fork();
    int rc, status;

    if (pid < 0)
        return -1;
    if (pid == 0)
        _exit(atlas_test_tone(sink, TONE_SECONDS, TONE_FREQ_HZ, TONE_GAIN) == 0 ? 0 : 1);
    rc = capture_levels(card, device, TONE_CAPTURE_MS, st);
    waitpid(pid, &status, 0);
    if (rc == 0 && !(WIFEXITED(status) && WEXITSTATUS(status) == 0))
        return -2;   /* el tono no se pudo reproducir: no hay conclusión */
    return rc;
}

int atlas_volume_inaudible(const AtlasNode *n)
{
    unsigned loudest = 0;
    int i;

    if (n->mute)
        return 1;
    for (i = 0; i < n->volume.channels; i++)
        if (n->volume.value[i] > loudest)
            loudest = n->volume.value[i];
    return n->volume.channels > 0 && loudest < INAUDIBLE_PERCENT * 65536u / 100;
}

static void set_detail(AtlasOutputCheck *r)
{
    switch (r->verdict) {
    case ATLAS_OUT_SOUND:
        snprintf(r->detail, sizeof(r->detail), _("sale señal por la tarjeta %d (pico %.1f dBFS en What U Hear%s)"),
                 r->card, r->peak_dbfs, r->tone_used ? _(", con tono de prueba") : "");
        break;
    case ATLAS_OUT_MUTE_CHIP:
        snprintf(r->detail, sizeof(r->detail),
                 _("la tarjeta %d reproduce pero sale SILENCIO DIGITAL: ni un tono de prueba llega a la salida "
                 "(chip mudo, típico al volver de una máquina virtual)"), r->card);
        break;
    case ATLAS_OUT_QUIET:
        snprintf(r->detail, sizeof(r->detail), _("silencio en la tarjeta %d sin nada sonando (no concluyente)"), r->card);
        break;
    case ATLAS_OUT_VOLUME_ZERO:
        break;   /* el detalle, con el volumen, lo pone atlas_output_check */
    default:
        break;
    }
}

int atlas_output_check(int allow_tone, AtlasOutputCheck *r)
{
    AtlasAudio *a = calloc(1, sizeof(*a));
    const AtlasNode *sink;
    AtlasLevelStats passive, tone;
    int rc;

    memset(r, 0, sizeof(*r));
    memset(&tone, 0, sizeof(tone));
    r->verdict = ATLAS_OUT_UNMEASURABLE;
    r->card = r->device = -1;
    r->peak_dbfs = ATLAS_DBFS_FLOOR;
    if (!a)
        return -1;
    if (atlas_audio_query(a) != 0 || !(sink = atlas_audio_default_sink(a)) || sink->alsa_card < 0) {
        snprintf(r->detail, sizeof(r->detail), _("la salida por defecto no es una tarjeta ALSA"));
        goto out;
    }
    r->card = sink->alsa_card;
    snprintf(r->sink, sizeof(r->sink), "%s", sink->name);
    atlas_card_pci_address(r->card, r->pci, sizeof(r->pci));
    r->device = atlas_loopback_device(r->card);
    /* antes de medir: con este volumen lo que llega a la tarjeta no se oye */
    if (atlas_volume_inaudible(sink)) {
        r->verdict = ATLAS_OUT_VOLUME_ZERO;
        if (sink->mute)
            snprintf(r->detail, sizeof(r->detail), _("la salida está silenciada (mute)"));
        else
            snprintf(r->detail, sizeof(r->detail), _("la salida está al %.0f %%: casi no se oye"),
                     atlas_volume_percent(&sink->volume));
        goto out;
    }
    if (r->device < 0) {
        snprintf(r->detail, sizeof(r->detail), _("la tarjeta %d no tiene captura What U Hear: no medible"), r->card);
        goto out;
    }
    if (capture_levels(r->card, r->device, PASSIVE_CAPTURE_MS, &passive) != 0) {
        snprintf(r->detail, sizeof(r->detail), _("What U Hear (hw:%d,%d) ocupado o sin respuesta"), r->card, r->device);
        goto out;
    }
    r->peak_dbfs = atlas_level_dbfs(passive.peak);
    if (!passive.nonzero && allow_tone) {
        rc = capture_with_tone(sink->name, r->card, r->device, &tone);
        if (rc == 0) {
            r->tone_used = 1;
            r->peak_dbfs = atlas_level_dbfs(tone.peak);
        } else if (rc == -2) {
            snprintf(r->detail, sizeof(r->detail), _("no se pudo reproducir el tono de prueba (pw-cat)"));
            goto out;
        }
    }
    r->verdict = atlas_output_verdict(&passive, r->tone_used, &tone);
    set_detail(r);
out:
    free(a);
    return 0;
}

/* ============================================================ comandos */

static void cooldown_path(char *out, size_t n)
{
    atlas_path_join(out, n, atlas_state_dir(), "card-reset.last");
}

static int reset_is_recent(void)
{
    char path[PATH_MAX];
    struct stat st;
    cooldown_path(path, sizeof(path));
    return stat(path, &st) == 0 && time(NULL) - st.st_mtime < CARD_RESET_COOLDOWN_S;
}

static void mark_reset(void)
{
    char path[PATH_MAX], now[64];
    atlas_mkdirs(atlas_state_dir());
    cooldown_path(path, sizeof(path));
    atlas_timestamp(now, sizeof(now), 0);
    atlas_write_file_atomic(path, now);
}

static void print_check(const AtlasOutputCheck *r)
{
    static const char *mark[] = { "✓", "✗", "?", "·", "?" };
    printf(_("%s Sonido real en la salida: %s\n"), mark[r->verdict], r->detail);
    if (r->verdict == ATLAS_OUT_MUTE_CHIP)
        printf(_("  → audio-profile card-reset   (reinicia la tarjeta %s; pide tu contraseña)\n"),
               r->pci[0] ? r->pci : "");
}

static void print_check_json(const AtlasOutputCheck *r)
{
    JsonBuilder *b = json_builder_new();
    json_builder_begin_object(b);
    atlas_json_kv_str(b, "verdict", atlas_output_verdict_name(r->verdict));
    atlas_json_kv_int(b, "card", r->card);
    atlas_json_kv_int(b, "device", r->device);
    atlas_json_kv_str(b, "pci", r->pci);
    atlas_json_kv_str(b, "sink", r->sink);
    atlas_json_kv_bool(b, "tone_used", r->tone_used);
    json_builder_set_member_name(b, "peak_dbfs");
    json_builder_add_double_value(b, r->peak_dbfs);
    atlas_json_kv_str(b, "detail", r->detail);
    json_builder_end_object(b);
    atlas_json_print(b);   /* imprime y libera */
}

/* El daemon no tiene terminal: abre una para que pkexec pregunte la
 * contraseña ahí (sin depender de un agente gráfico de polkit). */
static int open_reset_terminal(const char *self)
{
    static const char *terms[] = { "kitty", "foot", "alacritty", "xterm" };
    const char *env = getenv("TERMINAL");
    const char *term = NULL;
    size_t i;

    if (env && *env && atlas_have_cmd(env))
        term = env;
    for (i = 0; !term && i < G_N_ELEMENTS(terms); i++)
        if (atlas_have_cmd(terms[i]))
            term = terms[i];
    if (!term)
        return -1;
    {
        char *argv[] = { (char *)term, "-e", (char *)self, "card-reset", "--from-daemon", NULL };
        return g_spawn_async(NULL, argv, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_STDOUT_TO_DEV_NULL |
                             G_SPAWN_STDERR_TO_DEV_NULL, NULL, NULL, NULL, NULL) ? 0 : -1;
    }
}

static void notify_user(const char *title, const char *body)
{
    if (!atlas_conf_bool("watch.notify") || !atlas_have_cmd("notify-send"))
        return;
    atlas_runl(NULL, 3000, "notify-send", "-a", "Atlas Audio", "-i", "audio-card", title, body, NULL);
}

int atlas_cmd_card_check(int argc, char **argv)
{
    AtlasOutputCheck r;
    int i, autom = 0;

    for (i = 0; i < argc; i++) {
        if (!strcmp(argv[i], "--auto"))
            autom = 1;
        else {
            fprintf(stderr, _("Uso: audio-profile card-check [--json] [--auto]\n"));
            return 2;
        }
    }
    if (autom)
        atlas_msleep(CARD_RETURN_SETTLE_MS);
    atlas_output_check(1, &r);
    if (atlas_json_mode)
        print_check_json(&r);
    else
        print_check(&r);

    if (autom && r.verdict == ATLAS_OUT_MUTE_CHIP) {
        char self[PATH_MAX];
        ssize_t l = readlink("/proc/self/exe", self, sizeof(self) - 1);
        if (reset_is_recent() || l <= 0) {
            notify_user(_("La tarjeta de sonido sigue muda"),
                        _("Ya se reinició hace poco. Prueba `audio-profile card-reset` o reinicia el PC."));
        } else {
            self[l] = '\0';
            notify_user(_("Tarjeta de sonido muda"),
                        _("Volvió sin sonido (¿de la VM?). Se abre una terminal para reiniciarla: pide tu contraseña."));
            if (open_reset_terminal(self) != 0)
                notify_user(_("No pude abrir una terminal"), "Ejecuta: audio-profile card-reset");
        }
    }
    return r.verdict == ATLAS_OUT_MUTE_CHIP ? 1 : 0;
}

/* Unidades de usuario que tienen la tarjeta abierta. El daemon de Atlas no
 * se para: él mismo puede ser quien lanzó este comando. */
static const char *const audio_units_stop[] = {
    "atlas-easyeffects.service", "atlas-upmix.service", "pipewire-pulse.socket", "pipewire.socket",
    "pipewire-pulse.service", "wireplumber.service", "pipewire.service", NULL
};
static const char *const audio_units_start[] = {
    "pipewire.socket", "pipewire-pulse.socket", "pipewire.service", "wireplumber.service",
    "pipewire-pulse.service", NULL
};

static int unit_active(const char *unit)
{
    return atlas_runl(NULL, 5000, "systemctl", "--user", "is-active", "--quiet", unit, NULL) == 0;
}

static void units_ctl(const char *verb, const char *const *units)
{
    const char *argv[16];
    int n = 0;
    argv[n++] = "systemctl";
    argv[n++] = "--user";
    argv[n++] = verb;
    for (; *units && n < 15; units++)
        argv[n++] = *units;
    argv[n] = NULL;
    atlas_run(argv, NULL, 30000, 0);
}

/* El ayudante corre como root: solo se acepta si es de root y nadie más
 * puede escribirlo (si no, pkexec sería una puerta a root). */
static int helper_trusted(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode) && st.st_uid == 0 && !(st.st_mode & (S_IWGRP | S_IWOTH));
}

static int run_pkexec(const char *helper, const char *pci)
{
    char *argv[] = { "pkexec", (char *)helper, (char *)pci, NULL };
    int status = -1;
    GError *err = NULL;
    /* hereda la terminal: pkexec pregunta la contraseña ahí mismo */
    if (!g_spawn_sync(NULL, argv, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_CHILD_INHERITS_STDIN, NULL, NULL,
                      NULL, NULL, &status, &err)) {
        fprintf(stderr, _("No pude ejecutar pkexec: %s\n"), err ? err->message : "?");
        g_clear_error(&err);
        return -1;
    }
    return g_spawn_check_wait_status(status, NULL) ? 0 : 1;
}

static int confirm(const char *pci, int card)
{
    char line[16];
    printf(_("Se reiniciará la tarjeta %d (%s): el audio se corta unos segundos.\n¿Continuar? [s/N] "), card, pci);
    fflush(stdout);
    if (!fgets(line, sizeof(line), stdin))
        return 0;
    return line[0] == 's' || line[0] == 'S' || line[0] == 'y' || line[0] == 'Y';
}

int atlas_cmd_card_reset(int argc, char **argv)
{
    AtlasOutputCheck before, after;
    const char *helper = ATLAS_CARD_RESET_HELPER;
    int i, yes = 0, from_daemon = 0, ee_was = 0, upmix_was = 0, rc;

    for (i = 0; i < argc; i++) {
        if (!strcmp(argv[i], "--yes"))
            yes = 1;
        else if (!strcmp(argv[i], "--from-daemon"))
            from_daemon = 1;
        else {
            fprintf(stderr, _("Uso: audio-profile card-reset [--yes]\n"));
            return 2;
        }
    }
    if (from_daemon)
        puts(_("Atlas: la tarjeta de sonido volvió muda (sale silencio digital).\n"));

    atlas_output_check(0, &before);
    if (before.card < 0 || !before.pci[0]) {
        fprintf(stderr, _("No encuentro la tarjeta PCI de la salida por defecto (%s).\n"), before.detail);
        rc = 1;
        goto done;
    }
    if (!helper_trusted(helper)) {
        fprintf(stderr, _("Falta el ayudante root %s (o no es de root).\nInstálalo con: sudo make install-root\n"),
                helper);
        rc = 1;
        goto done;
    }
    if (!yes && !confirm(before.pci, before.card)) {
        puts(_("Cancelado."));
        rc = 1;
        goto done;
    }

    ee_was = unit_active("atlas-easyeffects.service");
    upmix_was = unit_active("atlas-upmix.service");
    puts(_("1/3 Parando el audio para soltar la tarjeta…"));
    units_ctl("stop", audio_units_stop);

    puts(_("2/3 Reiniciando la tarjeta (pkexec pide tu contraseña)…"));
    fflush(stdout);
    rc = run_pkexec(helper, before.pci);
    if (rc == 0)
        mark_reset();

    /* el audio vuelve siempre, haya funcionado el reinicio o no */
    puts(_("3/3 Arrancando el audio…"));
    units_ctl("start", audio_units_start);
    atlas_audio_wait_ready(NULL, 10000);
    if (ee_was)
        atlas_runl(NULL, 15000, "systemctl", "--user", "start", "atlas-easyeffects.service", NULL);
    if (upmix_was)
        atlas_runl(NULL, 15000, "systemctl", "--user", "start", "atlas-upmix.service", NULL);

    if (rc != 0) {
        fprintf(stderr, _("\nEl reinicio no se hizo (contraseña cancelada o error del ayudante).\n"));
        goto done;
    }
    atlas_msleep(CARD_RETURN_SETTLE_MS);
    atlas_output_check(1, &after);
    printf("\n");
    print_check(&after);
    rc = after.verdict == ATLAS_OUT_MUTE_CHIP ? 1 : 0;
done:
    if (from_daemon) {
        printf(_("\nPulsa Intro para cerrar."));
        fflush(stdout);
        getchar();
    }
    return rc;
}

/* ============================================================== daemon */

void atlas_silence_after_card_return(const char *self_exe)
{
    char *argv[] = { (char *)self_exe, "card-check", "--auto", NULL };
    if (!self_exe || !*self_exe || !atlas_conf_bool("card.auto_check"))
        return;
    g_spawn_async(NULL, argv, NULL, G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL, NULL, NULL, NULL,
                  NULL);
}
