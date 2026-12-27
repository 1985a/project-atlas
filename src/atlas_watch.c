#define _GNU_SOURCE
#include <dirent.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <alsa/asoundlib.h>
#include <gio/gio.h>
#include <glib-unix.h>
#include <gio/gunixfdlist.h>

#include "atlas.h"
#include "atlas_i18n.h"
#include "atlas_deps.h"
#include "atlas_ee.h"
#include "atlas_audio.h"
#include "atlas_auto.h"
#include "atlas_base.h"
#include "atlas_dsp.h"
#include "atlas_output.h"
#include "atlas_health.h"
#include "atlas_hwdb.h"
#include "atlas_recover.h"
#include "atlas_silence.h"
#include "atlas_steam.h"
#include "atlas_eq.h"
#include "atlas_nowplaying.h"
#include "atlas_watch.h"
#include "atlas_smartvol.h"
#include "atlas_rt.h"
#include <signal.h>

static GDBusConnection *sysbus;
static int inhibit_fd = -1;
static int sleeping;
static GMainLoop *loop;

/* Una línea del registro del daemon (journalctl), con fecha. */
static void logm(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void logm(const char *fmt, ...)
{
    char ts[64];
    va_list ap;

    atlas_timestamp(ts, sizeof(ts), 0);
    printf("[%s] ", ts);
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    putchar('\n');
    fflush(stdout);
}

/* ============================================================ inhibidor */

static void take_inhibitor(void)
{
    GUnixFDList *fds = NULL;
    GError *err = NULL;
    GVariant *r;

    if (inhibit_fd >= 0 || !sysbus || !atlas_conf_bool("watch.quiesce_before_sleep"))
        return;
    r = g_dbus_connection_call_with_unix_fd_list_sync(
        sysbus, "org.freedesktop.login1", "/org/freedesktop/login1",
        "org.freedesktop.login1.Manager", "Inhibit",
        g_variant_new("(ssss)", "sleep", "audio-profile",
                      _("Cerrar el audio antes de suspender (BUG-001)"), "delay"),
        G_VARIANT_TYPE("(h)"), G_DBUS_CALL_FLAGS_NONE, 5000, NULL, &fds, NULL, &err);
    if (!r) {
        logm(_("no se pudo tomar el inhibidor de logind: %s"), err ? err->message : "?");
        g_clear_error(&err);
        return;
    }
    {
        gint32 idx;
        g_variant_get(r, "(h)", &idx);
        inhibit_fd = g_unix_fd_list_get(fds, idx, &err);
        g_clear_error(&err);
    }
    g_variant_unref(r);
    g_object_unref(fds);
}

static void release_inhibitor(void)
{
    if (inhibit_fd >= 0) {
        close(inhibit_fd);
        inhibit_fd = -1;
    }
}

/* ======================================================= antes / después */

static void path_in_state(char *buf, size_t n, const char *name)
{
    snprintf(buf, n, "%s/%s", atlas_state_dir(), name);
}

static int card_selected(const AtlasCard *c, const AtlasHwDb *db)
{
    const char *mode = atlas_conf_get("watch.quiesce_cards");
    const AtlasHwEntry *e;

    if (c->alsa_card < 0 || !c->active_profile[0] || !strcmp(c->active_profile, "off"))
        return 0;
    if (!strcmp(mode, "all"))
        return 1;
    e = atlas_hwdb_for_card(db, c->alsa_card);
    if (!strcmp(mode, "db"))
        return e && atlas_hw_has_quirk(e, "close-pcm-before-sleep");
    /* lista: ids de la DB o nombres de tarjeta */
    {
        char list[512], *t, *save = NULL;
        snprintf(list, sizeof(list), "%s", mode);
        for (t = strtok_r(list, ", ", &save); t; t = strtok_r(NULL, ", ", &save))
            if (!strcmp(t, c->name) || (e && !strcmp(t, e->id)))
                return 1;
    }
    return 0;
}

void atlas_watch_before_sleep(void)
{
    AtlasAudio *a = malloc(sizeof(*a));
    AtlasHwDb *db = malloc(sizeof(*db));
    AtlasPcmFlowInfo flows[16];
    JsonBuilder *b;
    JsonGenerator *g;
    JsonNode *root;
    gchar *txt;
    char snap[PATH_MAX], st[PATH_MAX], ts[64];
    int i, nflows, quiesce = atlas_conf_bool("watch.quiesce_before_sleep");

    if (!a || !db) {
        free(a);
        free(db);
        return;
    }
    path_in_state(snap, sizeof(snap), "sleep-snapshot.json");
    path_in_state(st, sizeof(st), "sleep-state.json");
    atlas_mkdirs(atlas_state_dir());

    if (atlas_audio_query(a) != 0) {
        logm(_("antes de suspender: pipewire-pulse no responde; no se cierra nada"));
        free(a);
        free(db);
        return;
    }
    atlas_audio_save_snapshot(a, snap);
    atlas_hwdb_load(db);
    nflows = atlas_pcm_scan_running(flows, 16, 0);

    atlas_timestamp(ts, sizeof(ts), 0);
    b = json_builder_new();
    json_builder_begin_object(b);
    atlas_json_kv_str(b, "time", ts);
    atlas_json_kv_int(b, "running_pcms", nflows);
    atlas_json_kv_int(b, "playback_streams", a->playback_streams);
    atlas_json_kv_bool(b, "restored", 0);
    json_builder_set_member_name(b, "quiesced");
    json_builder_begin_array(b);
    for (i = 0; quiesce && i < a->ncards; i++) {
        const AtlasCard *c = &a->cards[i];
        if (!card_selected(c, db))
            continue;
        if (atlas_audio_set_card_profile(c->name, "off") == 0) {
            json_builder_begin_object(b);
            atlas_json_kv_str(b, "card", c->name);
            atlas_json_kv_str(b, "profile", c->active_profile);
            json_builder_end_object(b);
            logm(_("antes de suspender: %s cerrada (perfil %s)"), c->description, c->active_profile);
        }
    }
    json_builder_end_array(b);
    json_builder_end_object(b);

    root = json_builder_get_root(b);
    g = json_generator_new();
    json_generator_set_pretty(g, TRUE);
    json_generator_set_root(g, root);
    txt = json_generator_to_data(g, NULL);
    atlas_write_file_atomic(st, txt);
    g_free(txt);
    json_node_unref(root);
    g_object_unref(g);
    g_object_unref(b);
    free(a);
    free(db);
}

/* Restaura las tarjetas cerradas antes de dormir. Devuelve cuántas. */
static int restore_quiesced(void)
{
    char st[PATH_MAX], *data;
    JsonParser *p;
    int n = 0;

    path_in_state(st, sizeof(st), "sleep-state.json");
    data = atlas_read_file(st, 1 << 16);
    if (!data)
        return 0;
    p = json_parser_new();
    if (json_parser_load_from_data(p, data, -1, NULL) && JSON_NODE_HOLDS_OBJECT(json_parser_get_root(p))) {
        JsonObject *o = json_node_get_object(json_parser_get_root(p));
        JsonArray *q = json_object_has_member(o, "quiesced") ? json_object_get_array_member(o, "quiesced") : NULL;
        int restored = json_object_has_member(o, "restored") && json_object_get_boolean_member(o, "restored");
        guint i;
        if (!restored && q) {
            /* pipewire-pulse puede tardar tras el resume */
            atlas_audio_wait_ready(NULL, 6000);
            for (i = 0; i < json_array_get_length(q); i++) {
                JsonObject *c = json_array_get_object_element(q, i);
                const char *card = json_object_get_string_member(c, "card");
                const char *prof = json_object_get_string_member(c, "profile");
                int tries;
                for (tries = 0; tries < 3; tries++) {
                    if (atlas_audio_set_card_profile(card, prof) == 0) {
                        logm(_("después de reanudar: %s → %s"), card, prof);
                        n++;
                        break;
                    }
                    atlas_msleep(1000);
                }
            }
            json_object_set_boolean_member(o, "restored", TRUE);
            {
                JsonGenerator *g = json_generator_new();
                gchar *txt;
                json_generator_set_root(g, json_parser_get_root(p));
                json_generator_set_pretty(g, TRUE);
                txt = json_generator_to_data(g, NULL);
                atlas_write_file_atomic(st, txt);
                g_free(txt);
                g_object_unref(g);
            }
        }
    }
    g_object_unref(p);
    free(data);
    return n;
}

static void prune_reports(int keep)
{
    char dir[PATH_MAX];
    struct dirent **list;
    int n, i;

    snprintf(dir, sizeof(dir), "%s/reports", atlas_state_dir());
    n = scandir(dir, &list, NULL, alphasort);
    if (n < 0)
        return;
    for (i = 0; i < n; i++) {
        if (list[i]->d_name[0] != '.' && i < n - keep - 2) {
            char f[PATH_MAX + 260];
            snprintf(f, sizeof(f), "%s/%s", dir, list[i]->d_name);
            unlink(f);
        }
        free(list[i]);
    }
    free(list);
}

void atlas_watch_after_resume(void)
{
    char snap[PATH_MAX], report[1024], rlog[1024], cur[128];
    AtlasAudio *s = malloc(sizeof(*s));
    int settle = atlas_conf_int("watch.settle_ms"), restored, rc = 0;

    if (settle < 0 || settle > 30000)
        settle = 2500;
    atlas_msleep(settle);
    restored = restore_quiesced();
    if (restored)
        atlas_msleep(1500);

    path_in_state(snap, sizeof(snap), "sleep-snapshot.json");
    if (s && atlas_audio_load_snapshot(s, snap) == 0) {
        int n = atlas_audio_restore(s, atlas_conf_bool("recover.restore_volumes"), rlog, sizeof(rlog));
        if (n > 0)
            logm("restaurado tras reanudar: %s", rlog);
    }
    free(s);

    if (atlas_conf_bool("watch.auto_recover")) {
        AtlasRecoverOpts o;
        int saved = atlas_json_mode;
        memset(&o, 0, sizeof(o));
        o.trigger = "resume";
        o.snapshot = snap;
        atlas_json_mode = 0;
        rc = atlas_recover(&o, report, sizeof(report));
        atlas_json_mode = saved;
        if (rc != 0)
            atlas_notify("audio-card", _("Audio sin recuperar tras suspender"),
                   _("Atlas no pudo restaurar el sonido. Abre Atlas Audio → Recuperación."));
        prune_reports(60);
    }

    atlas_current_profile(cur, sizeof(cur));
    if (rc == 0 && atlas_conf_bool("watch.reapply_profile") && strcmp(cur, "ninguno")) {
        logm(_("reaplicando perfil %s"), cur);
        atlas_apply_profile_id(cur, 1);
    }
}

/* ============================================================ D-Bus */

static void ctl_open(void);
static void schedule_enforce(guint ms);

static void on_prepare_for_sleep(GDBusConnection *c, const gchar *sender, const gchar *path,
                                 const gchar *iface, const gchar *signal, GVariant *params,
                                 gpointer data)
{
    gboolean going;
    (void)c; (void)sender; (void)path; (void)iface; (void)signal; (void)data;

    g_variant_get(params, "(b)", &going);
    if (going) {
        sleeping = 1;
        logm(_("logind: preparando suspensión"));
        if (atlas_conf_bool("watch.quiesce_before_sleep"))
            atlas_watch_before_sleep();
        release_inhibitor();
    } else {
        logm("logind: sistema reanudado");
        atlas_watch_after_resume();
        sleeping = 0;
        take_inhibitor();
        ctl_open();   /* el driver puede haber recreado los controles */
        schedule_enforce(3000);
    }
}

/* ============================================= eventos de la tarjeta (ALSA) */

/*
 * En vez de preguntar a amixer cada pocos segundos, el daemon se suscribe a
 * los eventos del mezclador de la tarjeta: duerme hasta que cambia un control
 * (alguien mueve un volumen, el jack de auriculares...) y solo entonces mira.
 * Si la suscripción falla, se vuelve al sondeo periódico.
 */
#define JACK_SETTLE_MS 700
#define JACK_CHECKS 3

static snd_ctl_t *ctl;
static guint ctl_src, enforce_src, jack_src;
/* La tarjeta desapareció (passthrough a la VM, recarga del driver): cuando
 * vuelva hay que comprobar que suena, porque puede volver muda. */
static int card_lost;
static char self_exe[PATH_MAX];   /* esta CLI, para lanzar comprobaciones aparte */

static void run_enforce(void)
{
    char what[1024];
    if (sleeping || !atlas_conf_bool("base.enforce"))
        return;
    if (atlas_base_enforce(what, sizeof(what)) > 0)
        logm("base: restaurado %s", what);
}

static gboolean enforce_cb(gpointer data)
{
    (void)data;
    enforce_src = 0;
    run_enforce();
    return G_SOURCE_REMOVE;
}

/* agrupa ráfagas de eventos (aplicar un perfil cambia 50 controles) */
static void schedule_enforce(guint ms)
{
    if (enforce_src)
        g_source_remove(enforce_src);
    enforce_src = g_timeout_add(ms, enforce_cb, NULL);
}

static int jack_checks;   /* repasos que quedan tras un evento del jack */

static gboolean jack_cb(gpointer data)
{
    (void)data;
    if (!sleeping)
        atlas_output_tick(self_exe);
    if (--jack_checks > 0)
        return G_SOURCE_CONTINUE;
    jack_src = 0;
    return G_SOURCE_REMOVE;
}

static void ctl_close(void)
{
    if (ctl_src)
        g_source_remove(ctl_src);
    ctl_src = 0;
    if (ctl)
        snd_ctl_close(ctl);
    ctl = NULL;
}

static gboolean on_ctl(gint fd, GIOCondition cond, gpointer data)
{
    snd_ctl_event_t *ev;
    int any = 0, jack = 0;
    (void)fd;
    (void)data;

    if (cond & (G_IO_ERR | G_IO_HUP | G_IO_NVAL)) {
        logm(_("eventos ALSA: la tarjeta se cerró; vuelvo al sondeo"));
        card_lost = 1;
        ctl_src = 0;
        snd_ctl_close(ctl);
        ctl = NULL;
        return G_SOURCE_REMOVE;
    }
    snd_ctl_event_alloca(&ev);
    while (snd_ctl_read(ctl, ev) > 0) {
        if (snd_ctl_event_get_type(ev) != SND_CTL_EVENT_ELEM)
            continue;
        any = 1;
        if (snd_ctl_event_elem_get_interface(ev) == SND_CTL_ELEM_IFACE_CARD)
            jack = 1;
    }
    if (sleeping)
        return G_SOURCE_CONTINUE;
    if (jack) {
        atlas_output_tick(self_exe);
        /* PipeWire se entera del jack a la vez que Atlas: mirar otra vez sus puertos */
        if (jack_src)
            g_source_remove(jack_src);
        jack_checks = JACK_CHECKS;
        jack_src = g_timeout_add(JACK_SETTLE_MS, jack_cb, NULL);
    }
    if (any)
        schedule_enforce(2000);
    return G_SOURCE_CONTINUE;
}

static void ctl_open(void)
{
    char hw_id[64], hw_dir[PATH_MAX], dev[32];
    struct pollfd pfd;
    int card;

    ctl_close();
    if (atlas_dsp_target(&card, hw_id, sizeof(hw_id), hw_dir, sizeof(hw_dir)) != 0)
        card = atlas_output_ports_card();
    if (card < 0) {
        card_lost = 1;
        return;
    }
    snprintf(dev, sizeof(dev), "hw:%d", card);
    if (snd_ctl_open(&ctl, dev, SND_CTL_NONBLOCK) < 0) {
        ctl = NULL;
        return;
    }
    if (snd_ctl_subscribe_events(ctl, 1) < 0 || snd_ctl_poll_descriptors(ctl, &pfd, 1) != 1) {
        snd_ctl_close(ctl);
        ctl = NULL;
        return;
    }
    ctl_src = g_unix_fd_add(pfd.fd, G_IO_IN | G_IO_ERR | G_IO_HUP, on_ctl, NULL);
    logm(_("eventos ALSA: escuchando la tarjeta %s (sin sondeo)"), dev);
    if (card_lost) {
        card_lost = 0;
        logm(_("la tarjeta volvió: compruebo que suena (card-check --auto)"));
        atlas_silence_after_card_return(self_exe);
    }
}

/* ================================== qué suena: eventos de pipewire-pulse */

/*
 * `pactl subscribe` avisa al instante cuando una aplicación empieza o deja de
 * sonar (eventos de sink-input), así que la detección automática no necesita
 * preguntar cada 2 s. El sondeo queda cada AUTO_POLL_SLOW_S para lo que no
 * genera evento (cambiar de pestaña en el navegador cambia el título, no el
 * stream). Si pactl muere (p. ej. al reiniciar pipewire-pulse) se relanza.
 */
#define AUTO_POLL_FAST_S   2    /* sin eventos de pactl */
#define AUTO_POLL_SLOW_S   6    /* con eventos de pactl */
#define AUTO_EVENT_DELAY_MS 300 /* agrupar ráfagas de eventos */
#define PACTL_RESTART_S    5

static GPid pactl_pid;
static guint pactl_out_src, auto_src;
static GIOChannel *pactl_out;

static void pulse_events_start(void);

/*
 * Ecualizador: mientras lo que suena es MPD, una conexión en espera
 * («idle player database») avisa al instante de cada cambio de canción.
 * No hay sondeo; si MPD se cierra se reintenta cada MPD_RETRY_MS, y solo
 * mientras haga falta.
 */
#define MPD_RETRY_MS 10000

static guint mpd_src;
static long long mpd_retry_at;

static gboolean on_mpd(gint fd, GIOCondition cond, gpointer data)
{
    int mask = -1;
    (void)fd;
    (void)data;

    if (cond & G_IO_IN)
        mask = atlas_np_idle_handle();
    else
        atlas_np_idle_close();
    if (mask > 0)
        atlas_eq_on_mpd_change(mask);
    if (mask < 0 || !atlas_np_idle_is_open()) {
        atlas_np_idle_close();
        mpd_src = 0;
        mpd_retry_at = atlas_now_ms() + MPD_RETRY_MS;
        return G_SOURCE_REMOVE;
    }
    return G_SOURCE_CONTINUE;
}

static void mpd_watch_sync(void)
{
    if (atlas_eq_wants_mpd()) {
        int fd;
        if (mpd_src || atlas_now_ms() < mpd_retry_at)
            return;
        fd = atlas_np_idle_fd();
        if (fd < 0) {
            mpd_retry_at = atlas_now_ms() + MPD_RETRY_MS;
            return;
        }
        mpd_src = g_unix_fd_add(fd, G_IO_IN | G_IO_ERR | G_IO_HUP, on_mpd, NULL);
    } else if (mpd_src) {
        g_source_remove(mpd_src);
        mpd_src = 0;
        atlas_np_idle_close();
    }
}

/*
 * Detector de voz de las llamadas: mientras hay una llamada abierta y algo
 * que bajar, se escucha lo que suena de la llamada (pw-record a 8 kHz mono,
 * casi sin coste) y la música solo baja cuando alguien habla.
 * node.dont-fallback: si el stream ya no existe, pw-record falla en vez de
 * escuchar el micrófono.
 */
#define VAD_MAX 4
#define VAD_BLOCK_BYTES 1600   /* 100 ms a 8 kHz, s16 mono */

typedef struct {
    GPid pid;
    guint src;
    GIOChannel *ch;
    int index;
    AtlasVad vad;
    unsigned char buf[VAD_BLOCK_BYTES];
    size_t have;
} VadMon;

static VadMon vads[VAD_MAX];
static int nvads, vad_published = -1;

static void schedule_auto(guint ms);

static void vad_publish(void)
{
    int i, voice = nvads ? 0 : -1;
    for (i = 0; i < nvads; i++)
        voice |= vads[i].vad.voice;
    if (voice == vad_published)
        return;
    vad_published = voice;
    atlas_duck_set_voice(voice);
    if (voice >= 0)
        logm("llamada: %s", voice ? "alguien habla" : "silencio");
    schedule_auto(100);
}

static void vad_stop(int i)
{
    if (vads[i].src)
        g_source_remove(vads[i].src);
    if (vads[i].ch)
        g_io_channel_unref(vads[i].ch);
    if (vads[i].pid > 0)
        kill(vads[i].pid, SIGTERM);   /* lo recoge su child watch */
    vads[i] = vads[--nvads];
}

static gboolean on_vad_data(GIOChannel *ch, GIOCondition cond, gpointer data)
{
    int index = GPOINTER_TO_INT(data), i, me = -1;
    gsize got = 0;

    for (i = 0; i < nvads; i++)
        if (vads[i].index == index && vads[i].ch == ch)
            me = i;
    if (me < 0)
        return G_SOURCE_REMOVE;
    if (cond & G_IO_IN) {
        VadMon *m = &vads[me];
        while (g_io_channel_read_chars(ch, (gchar *)m->buf + m->have, VAD_BLOCK_BYTES - m->have, &got, NULL) ==
                   G_IO_STATUS_NORMAL && got > 0) {
            m->have += got;
            if (m->have == VAD_BLOCK_BYTES) {
                short pcm[VAD_BLOCK_BYTES / 2];
                memcpy(pcm, m->buf, sizeof(pcm));
                if (atlas_vad_feed(&m->vad, atlas_vad_dbfs(pcm, VAD_BLOCK_BYTES / 2), atlas_now_ms()))
                    vad_publish();
                m->have = 0;
            }
        }
    }
    if (cond & (G_IO_HUP | G_IO_ERR)) {
        vads[me].src = 0;   /* se quita al volver G_SOURCE_REMOVE */
        vad_stop(me);
        vad_publish();
        return G_SOURCE_REMOVE;
    }
    return G_SOURCE_CONTINUE;
}

static void on_vad_exit(GPid pid, gint status, gpointer data)
{
    (void)status;
    (void)data;
    g_spawn_close_pid(pid);
}

static void vad_start(int index)
{
    char target[24], props[] = "{ node.name = atlas-voz node.dont-fallback = true node.dont-reconnect = true "
                               "node.dont-move = true node.passive = true application.name = \"Atlas\" "
                               "media.name = \"Atlas detector de voz\" }";
    char prog[] = "pw-record", o_p[] = "-P", o_t[] = "--target", o_raw[] = "--raw", o_rate[] = "--rate",
         rate[] = "8000", o_ch[] = "--channels", one[] = "1", o_fmt[] = "--format", s16[] = "s16",
         o_lat[] = "--latency", lat[] = "100ms", dash[] = "-";
    gchar *argv[] = { prog, o_p, props, o_t, target, o_raw, o_rate, rate, o_ch, one, o_fmt, s16, o_lat, lat, dash,
                      NULL };
    gint out_fd;
    VadMon *m;

    if (nvads >= VAD_MAX)
        return;
    snprintf(target, sizeof(target), "%d", index);
    m = &vads[nvads];
    memset(m, 0, sizeof(*m));
    if (!g_spawn_async_with_pipes(NULL, argv, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_DO_NOT_REAP_CHILD |
                                  G_SPAWN_STDERR_TO_DEV_NULL, NULL, NULL, &m->pid, NULL, &out_fd, NULL, NULL))
        return;
    m->index = index;
    m->ch = g_io_channel_unix_new(out_fd);
    g_io_channel_set_close_on_unref(m->ch, TRUE);
    g_io_channel_set_encoding(m->ch, NULL, NULL);
    g_io_channel_set_buffered(m->ch, FALSE);
    g_io_channel_set_flags(m->ch, G_IO_FLAG_NONBLOCK, NULL);
    m->src = g_io_add_watch(m->ch, G_IO_IN | G_IO_HUP | G_IO_ERR, on_vad_data, GINT_TO_POINTER(index));
    g_child_watch_add(m->pid, on_vad_exit, NULL);
    nvads++;
}

/* Detectores = lo que suena de las llamadas abiertas (tras cada pasada). */
static void vad_sync(void)
{
    int want[VAD_MAX], n = atlas_duck_call_streams(want, VAD_MAX), i, j, changed = 0;

    for (i = 0; i < nvads;) {
        int keep = 0;
        for (j = 0; j < n; j++)
            keep |= want[j] == vads[i].index;
        if (keep) {
            i++;
        } else {
            vad_stop(i);
            changed = 1;
        }
    }
    for (j = 0; j < n; j++) {
        int have = 0;
        for (i = 0; i < nvads; i++)
            have |= vads[i].index == want[j];
        if (!have) {
            vad_start(want[j]);
            changed = 1;
        }
    }
    if (changed)
        vad_publish();
}

static void vad_expire_all(void)
{
    int i, changed = 0;
    for (i = 0; i < nvads; i++)
        changed |= atlas_vad_expire(&vads[i].vad, atlas_now_ms());
    if (changed)
        vad_publish();
}

static guint fade_src;

static gboolean fade_cb(gpointer data)
{
    (void)data;
    if (atlas_duck_fade_step())
        return G_SOURCE_CONTINUE;
    fade_src = 0;
    return G_SOURCE_REMOVE;
}

/* los cambios suaves de volumen avanzan solos, aparte de las comprobaciones */
static void fade_sync(void)
{
    if (!fade_src && atlas_duck_fading())
        fade_src = g_timeout_add(ATLAS_DUCK_FADE_STEP_MS, fade_cb, NULL);
}

static guint sv_src;

static gboolean sv_cb(gpointer data);

/* Smart Volume por software: reajusta tras cargar un preset o al cambiar
 * perfil/salida/configuración; solo programa un aviso si lo pide. */
static void sv_sync(void)
{
    int ms = atlas_sv_tick();
    if (ms > 0 && !sv_src)
        sv_src = g_timeout_add((guint)ms, sv_cb, NULL);
}

static gboolean sv_cb(gpointer data)
{
    (void)data;
    sv_src = 0;
    if (!sleeping)
        sv_sync();
    return G_SOURCE_REMOVE;
}

/* al arrancar: presets y preset cargado al día sin esperar a un evento */
/* Con la sesión ya cargada: ¿falta algún programa?, ¿está abierto EasyEffects? */
#define COMPANIONS_CHECK_S 15

static gboolean companions_check(gpointer data)
{
    (void)data;
    atlas_deps_watch(self_exe);
    atlas_ee_watchdog(self_exe);
    return G_SOURCE_REMOVE;
}

static gboolean sv_start(gpointer data)
{
    (void)data;
    atlas_sv_preset_loaded();
    sv_sync();
    return G_SOURCE_REMOVE;
}

static gboolean auto_cb(gpointer data)
{
    int recheck_ms;
    (void)data;
    auto_src = 0;
    if (sleeping)
        return G_SOURCE_REMOVE;
    recheck_ms = atlas_auto_tick();
    fade_sync();
    sv_sync();
    vad_sync();
    mpd_watch_sync();
    if (recheck_ms > 0)   /* un cambio esperando confirmación */
        auto_src = g_timeout_add((guint)recheck_ms, auto_cb, NULL);
    return G_SOURCE_REMOVE;
}

static void schedule_auto(guint ms)
{
    if (auto_src)
        g_source_remove(auto_src);
    auto_src = g_timeout_add(ms, auto_cb, NULL);
}

static gboolean on_pactl_line(GIOChannel *ch, GIOCondition cond, gpointer data)
{
    gchar *line = NULL;
    int relevant = 0;
    (void)data;

    if (cond & G_IO_IN) {
        while (g_io_channel_read_line(ch, &line, NULL, NULL, NULL) == G_IO_STATUS_NORMAL && line) {
            /* source-output: una llamada abre el micrófono (bajar volumen) */
            if (strstr(line, "sink-input") || strstr(line, "source-output"))
                relevant = 1;
            g_free(line);
            line = NULL;
        }
    }
    if (relevant && !sleeping)
        schedule_auto(AUTO_EVENT_DELAY_MS);
    if (cond & (G_IO_HUP | G_IO_ERR)) {
        pactl_out_src = 0;
        return G_SOURCE_REMOVE;   /* el proceso terminó: on_pactl_exit lo relanza */
    }
    return G_SOURCE_CONTINUE;
}

static gboolean restart_pulse_events(gpointer data)
{
    (void)data;
    pulse_events_start();
    return G_SOURCE_REMOVE;
}

static void on_pactl_exit(GPid pid, gint status, gpointer data)
{
    (void)status;
    (void)data;
    g_spawn_close_pid(pid);
    pactl_pid = 0;
    if (pactl_out_src)
        g_source_remove(pactl_out_src);
    pactl_out_src = 0;
    if (pactl_out)
        g_io_channel_unref(pactl_out);
    pactl_out = NULL;
    g_timeout_add_seconds(PACTL_RESTART_S, restart_pulse_events, NULL);
}

static void pulse_events_start(void)
{
    char program[] = "pactl", subcommand[] = "subscribe";
    gchar *argv[] = { program, subcommand, NULL };   /* GLib pide char*, no const */
    gint out_fd;

    if (pactl_pid || !atlas_have_cmd("pactl"))
        return;
    if (!g_spawn_async_with_pipes(NULL, argv, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_DO_NOT_REAP_CHILD |
                                  G_SPAWN_STDERR_TO_DEV_NULL, NULL, NULL, &pactl_pid, NULL, &out_fd, NULL,
                                  NULL)) {
        pactl_pid = 0;
        return;
    }
    pactl_out = g_io_channel_unix_new(out_fd);
    g_io_channel_set_close_on_unref(pactl_out, TRUE);
    g_io_channel_set_flags(pactl_out, G_IO_FLAG_NONBLOCK, NULL);
    pactl_out_src = g_io_add_watch(pactl_out, G_IO_IN | G_IO_HUP | G_IO_ERR, on_pactl_line, NULL);
    g_child_watch_add(pactl_pid, on_pactl_exit, NULL);
}

/* Temporizador de respaldo: lo que no avisa con eventos. */
static gboolean auto_tick(gpointer data)
{
    static int elapsed;
    int base_every, ee_every = atlas_conf_int("ee.watchdog_seconds"), auto_every = pactl_pid ? AUTO_POLL_SLOW_S : AUTO_POLL_FAST_S;
    (void)data;
    if (sleeping)
        return G_SOURCE_CONTINUE;
    elapsed += 2;
    /* con eventos ALSA el jack y la base solo se revisan como red de
     * seguridad (30 s / 5 min); sin ellos, como antes (2 s / 10 s) */
    if (!ctl || elapsed % 30 == 0)
        atlas_output_tick(self_exe);
    if (elapsed % auto_every == 0 && !auto_src)
        auto_cb(NULL);
    base_every = ctl ? 300 : (atlas_conf_int("base.enforce_seconds") > 1 ? atlas_conf_int("base.enforce_seconds") : 10);
    if (elapsed % base_every < 2)
        run_enforce();
    if (!ctl && elapsed % 60 == 0)
        ctl_open();   /* reintentar la suscripción */
    /* EasyEffects bloqueado no cambia de preset y cerrado no hace nada: se arregla solo */
    if (ee_every > 0 && elapsed % (ee_every < 30 ? 30 : ee_every) < 2)
        atlas_ee_watchdog(self_exe);
    if (elapsed % 10 == 0)
        atlas_surround_watch(self_exe);
    vad_expire_all();   /* por si la llamada deja de mandar sonido */
    /* programas con audio sin tiempo real: avisar (una vez por programa) */
    if (elapsed % 60 == 0)
        atlas_rt_watch();
    return G_SOURCE_CONTINUE;
}

static gboolean on_quit(gpointer data)
{
    g_main_loop_quit(data);
    return G_SOURCE_REMOVE;
}

int atlas_cmd_watch(int argc, char **argv)
{
    GError *err = NULL;
    int i;

    for (i = 0; i < argc; i++) {
        if (!strcmp(argv[i], "--simulate-resume")) {
            /* prueba manual del ciclo completo sin suspender */
            logm(_("simulación: antes de suspender"));
            atlas_watch_before_sleep();
            atlas_msleep(1500);
            logm(_("simulación: después de reanudar"));
            atlas_watch_after_resume();
            return 0;
        }
    }

    setvbuf(stdout, NULL, _IOLBF, 0);
    {
        /* el bucle nunca espera a la red: las consultas de Steam y de
         * géneros musicales las hace
         * otro proceso de esta misma CLI */
        char self[PATH_MAX];
        ssize_t l = readlink("/proc/self/exe", self, sizeof(self) - 1);
        if (l > 0) {
            self[l] = '\0';
            snprintf(self_exe, sizeof(self_exe), "%s", self);
            atlas_steam_set_background_lookups(self);
            atlas_np_set_background_lookups(self);
        }
    }
    sysbus = g_bus_get_sync(G_BUS_TYPE_SYSTEM, NULL, &err);
    if (!sysbus) {
        fprintf(stderr, _("No pude conectar con el bus del sistema: %s\n"), err ? err->message : "?");
        return 1;
    }
    g_dbus_connection_signal_subscribe(sysbus, "org.freedesktop.login1",
                                       "org.freedesktop.login1.Manager", "PrepareForSleep",
                                       "/org/freedesktop/login1", NULL, G_DBUS_SIGNAL_FLAGS_NONE,
                                       on_prepare_for_sleep, NULL, NULL);
    take_inhibitor();
    logm(_("Atlas watch %s: vigilando suspensión%s"), ATLAS_VERSION,
         inhibit_fd >= 0 ? _(" (inhibidor delay activo: se cierra el PCM antes de S3)") : "");

    /* si el daemon murió entre suspensión y reanudación */
    if (restore_quiesced())
        logm(_("restauradas tarjetas que quedaron cerradas de una suspensión anterior"));

    /* al iniciar sesión: base de volumen + perfil actual (sustituye al
     * `alsactl --file ~/.config/asound.state restore` manual) */
    if (atlas_conf_bool("watch.apply_on_start")) {
        char cur[128];
        atlas_audio_wait_ready(NULL, 10000);
        atlas_current_profile(cur, sizeof(cur));
        if (strcmp(cur, "ninguno") && atlas_apply_profile_id(cur, 1) == 0)
            logm(_("inicio: perfil %s aplicado sobre tu base de volumen"), cur);
        else if (atlas_base_apply() == 0)
            logm(_("inicio: base de volumen aplicada"));
    }

    ctl_open();
    atlas_output_tick(self_exe);   /* referencia del jack */
    pulse_events_start();
    g_timeout_add_seconds(2, auto_tick, NULL);
    g_timeout_add_seconds(3, sv_start, NULL);
    g_timeout_add_seconds(COMPANIONS_CHECK_S, companions_check, NULL);
    loop = g_main_loop_new(NULL, FALSE);
    g_unix_signal_add(SIGTERM, on_quit, loop);
    g_unix_signal_add(SIGINT, on_quit, loop);
    g_main_loop_run(loop);
    /* al cerrar (o reiniciar el servicio): nada se queda bajado */
    while (nvads)
        vad_stop(0);
    atlas_duck_restore_all();
    logm("fin");
    return 0;
}
