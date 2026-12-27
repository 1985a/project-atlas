#define _GNU_SOURCE
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>

#include <json-glib/json-glib.h>

#include "atlas.h"
#include "atlas_i18n.h"
#include "atlas_deps.h"
#include "atlas_ee.h"
#include "atlas_audio.h"
#include "atlas_auto.h"
#include "atlas_dsp.h"
#include "atlas_eq.h"
#include "atlas_health.h"
#include "atlas_output.h"
#include "atlas_tune.h"

typedef struct {
    int card;
    char hw_id[64];
    char jack[96];
    char hp_profile[128];
    char spk_profile[128];
    int ok;
} HpConfig;

static const char *jstr(JsonObject *o, const char *k)
{
    if (!o || !json_object_has_member(o, k) ||
        JSON_NODE_TYPE(json_object_get_member(o, k)) != JSON_NODE_VALUE)
        return "";
    return json_object_get_string_member(o, k);
}

static int load_config(HpConfig *c)
{
    char hw_dir[PATH_MAX], path[PATH_MAX + 16], *s;
    JsonParser *p;

    memset(c, 0, sizeof(*c));
    if (atlas_dsp_target(&c->card, c->hw_id, sizeof(c->hw_id), hw_dir, sizeof(hw_dir)) != 0 || !c->hw_id[0])
        return -1;
    snprintf(path, sizeof(path), "%s/card.json", hw_dir);
    s = atlas_read_file(path, 1 << 20);
    if (!s)
        return -1;
    p = json_parser_new();
    if (json_parser_load_from_data(p, s, -1, NULL) && JSON_NODE_HOLDS_OBJECT(json_parser_get_root(p))) {
        JsonObject *o = json_node_get_object(json_parser_get_root(p));
        if (json_object_has_member(o, "headphones") &&
            JSON_NODE_HOLDS_OBJECT(json_object_get_member(o, "headphones"))) {
            JsonObject *h = json_object_get_object_member(o, "headphones");
            snprintf(c->jack, sizeof(c->jack), "%s", jstr(h, "jack"));
            snprintf(c->hp_profile, sizeof(c->hp_profile), "%s", jstr(h, "card_profile"));
            snprintf(c->spk_profile, sizeof(c->spk_profile), "%s", jstr(h, "speakers_card_profile"));
            c->ok = 1;
        }
    }
    g_object_unref(p);
    free(s);
    return c->ok ? 0 : -1;
}

/* ================================================================ estado */

static void state_path(char *buf, size_t n)
{
    snprintf(buf, n, "%s/output.json", atlas_state_dir());
}

static void state_load(char *mode, size_t mn, char *spk, size_t sn)
{
    char path[PATH_MAX], *s;
    JsonParser *p;

    snprintf(mode, mn, "speakers");
    spk[0] = '\0';
    state_path(path, sizeof(path));
    s = atlas_read_file(path, 65536);
    if (!s)
        return;
    p = json_parser_new();
    if (json_parser_load_from_data(p, s, -1, NULL) && JSON_NODE_HOLDS_OBJECT(json_parser_get_root(p))) {
        JsonObject *o = json_node_get_object(json_parser_get_root(p));
        if (*jstr(o, "mode"))
            snprintf(mode, mn, "%s", jstr(o, "mode"));
        snprintf(spk, sn, "%s", jstr(o, "speakers_card_profile"));
    }
    g_object_unref(p);
    free(s);
}

static void state_save(const char *mode, const char *spk, const char *reason)
{
    char path[PATH_MAX], ts[64];
    JsonBuilder *b = json_builder_new();
    JsonGenerator *g = json_generator_new();
    JsonNode *root;
    gchar *txt;

    atlas_timestamp(ts, sizeof(ts), 0);
    json_builder_begin_object(b);
    atlas_json_kv_str(b, "mode", mode);
    atlas_json_kv_str(b, "speakers_card_profile", spk);
    atlas_json_kv_str(b, "reason", reason);
    atlas_json_kv_str(b, "changed", ts);
    json_builder_end_object(b);
    root = json_builder_get_root(b);
    json_generator_set_root(g, root);
    json_generator_set_pretty(g, TRUE);
    txt = json_generator_to_data(g, NULL);
    atlas_mkdirs(atlas_state_dir());
    state_path(path, sizeof(path));
    atlas_write_file_atomic(path, txt);
    g_free(txt);
    json_node_unref(root);
    g_object_unref(g);
    g_object_unref(b);
}

AtlasOutputMode atlas_output_mode(void)
{
    char mode[32], spk[128];
    state_load(mode, sizeof(mode), spk, sizeof(spk));
    return !strcmp(mode, "headphones") ? ATLAS_OUT_HEADPHONES : ATLAS_OUT_SPEAKERS;
}

const char *atlas_output_mode_name(AtlasOutputMode m)
{
    return m == ATLAS_OUT_HEADPHONES ? "headphones" : "speakers";
}

/* ================================================================ cambio */

static int card_has_profile(const AtlasCard *c, const char *p)
{
    int i;
    for (i = 0; c && p && *p && i < c->nprofiles; i++)
        if (!strcmp(c->profiles[i].name, p))
            return c->profiles[i].available;
    return 0;
}

/* ================================================= puertos de PipeWire */

static int is_headphones(const AtlasPort *p)
{
    return !strcmp(p->type, "Headphones") || !strcmp(p->type, "Headset");
}

static int is_input(const AtlasPort *p)
{
    return strstr(p->name, "input") || !strncmp(p->name, "[In]", 4);
}

static const AtlasPort *card_port(const AtlasCard *c, const char *name)
{
    int i;
    for (i = 0; i < c->nports; i++)
        if (!strcmp(c->ports[i].name, name))
            return &c->ports[i];
    return NULL;
}

/* Los auriculares enchufados mandan; de altavoces, los internos y si no la
 * salida de línea, siempre que tenga algo conectado. */
static void card_ports(const AtlasCard *c, const AtlasPort **hp, const AtlasPort **spk)
{
    int i;

    *hp = *spk = NULL;
    for (i = 0; i < c->nports; i++) {
        const AtlasPort *p = &c->ports[i];
        if (is_input(p))
            continue;
        if (is_headphones(p) && (!*hp || (p->available == 1 && (*hp)->available != 1)))
            *hp = p;
        else if (!strcmp(p->type, "Speaker") && (!*spk || strcmp((*spk)->type, "Speaker")))
            *spk = p;
        else if (!strcmp(p->type, "Line") && p->available != 0 && !*spk)
            *spk = p;
    }
}

/* Salida de la tarjeta que ahora suena por sus altavoces o sus auriculares. */
static const AtlasNode *port_sink(const AtlasAudio *a, const AtlasCard *c, const AtlasPort *spk, AtlasOutputMode *active)
{
    const AtlasNode *def = atlas_audio_default_sink(a);
    int i;

    for (i = 0; i < a->nsinks; i++) {
        const AtlasNode *s = &a->sinks[i];
        const AtlasPort *cur;

        if (s->is_monitor || s->alsa_card != c->alsa_card || (def && def->alsa_card >= 0 && s != def))
            continue;
        cur = card_port(c, s->active_port);
        if (!cur || (!is_headphones(cur) && strcmp(cur->name, spk->name)))
            continue;
        *active = is_headphones(cur) ? ATLAS_OUT_HEADPHONES : ATLAS_OUT_SPEAKERS;
        return s;
    }
    return NULL;
}

int atlas_output_ports_find(const AtlasAudio *a, AtlasPortOutput *o)
{
    const AtlasNode *def = atlas_audio_default_sink(a);
    int i;

    memset(o, 0, sizeof(*o));
    o->card = -1;
    if (def && !strcmp(def->api, "bluez5"))
        return 0;
    for (i = 0; i < a->ncards; i++) {
        const AtlasCard *c = &a->cards[i];
        const AtlasPort *hp, *spk;
        const AtlasNode *sink;

        /* con otra tarjeta en uso, el jack de esta no pinta nada */
        if (c->alsa_card < 0 || (def && def->alsa_card >= 0 && def->alsa_card != c->alsa_card))
            continue;
        card_ports(c, &hp, &spk);
        if (!hp || !spk)
            continue;
        sink = port_sink(a, c, spk, &o->active);
        if (!sink)
            continue;
        o->card = c->alsa_card;
        snprintf(o->card_name, sizeof(o->card_name), "%s", c->name);
        snprintf(o->sink, sizeof(o->sink), "%s", sink->name);
        snprintf(o->hp_port, sizeof(o->hp_port), "%s", hp->name);
        snprintf(o->spk_port, sizeof(o->spk_port), "%s", spk->name);
        o->plugged = hp->available;
        return 1;
    }
    return 0;
}

static int ports_query(AtlasPortOutput *o)
{
    AtlasAudio *a = malloc(sizeof(*a));
    int found = a && atlas_audio_query_outputs(a) == 0 && atlas_output_ports_find(a, o);

    free(a);
    return found;
}

int atlas_output_ports_card(void)
{
    static long long when;
    static int card = -1;
    AtlasPortOutput o;
    HpConfig cfg;

    if (!when || atlas_now_ms() - when > 60000) {
        card = load_config(&cfg) != 0 && ports_query(&o) ? o.card : -1;
        when = atlas_now_ms();
    }
    return card;
}

int atlas_output_port_control(int card, const char *name)
{
    static const char *const owned[] = { "Headphone", "Front Headphone", "Speaker", "Bass Speaker", "Auto-Mute Mode" };
    size_t i;

    for (i = 0; i < G_N_ELEMENTS(owned); i++)
        if (!strncmp(name, owned[i], strlen(owned[i])))
            return card >= 0 && atlas_output_ports_card() == card;
    return 0;
}

/* Perfil de la tarjeta que tiene el puerto: el preferido, el actual o el que
 * más entradas y salidas conserva. */
static const char *profile_for_port(const AtlasCard *c, const AtlasPort *p, const char *prefer)
{
    const AtlasCardProfile *best = NULL;
    int i;

    for (i = 0; i < c->nprofiles; i++) {
        const AtlasCardProfile *f = &c->profiles[i];
        if (!(p->profiles >> i & 1) || !f->available)
            continue;
        if (prefer && !strcmp(f->name, prefer))
            return f->name;
        if (!best || (strcmp(best->name, c->active_profile) &&
                      (!strcmp(f->name, c->active_profile) ||
                       f->sinks + f->sources > best->sinks + best->sources)))
            best = f;
    }
    return best ? best->name : c->active_profile;
}

/* Lleva el sonido al puerto de m. spk: perfil con el que sonaban los altavoces. */
static int ports_switch(AtlasAudio *a, AtlasOutputMode m, char *spk, size_t sn)
{
    AtlasPortOutput o;
    const AtlasCard *c;
    const AtlasPort *p;
    const char *name, *profile;

    if (!atlas_output_ports_find(a, &o))
        return -1;
    c = atlas_audio_card_by_alsa(a, o.card);
    name = m == ATLAS_OUT_HEADPHONES ? o.hp_port : o.spk_port;
    p = c ? card_port(c, name) : NULL;
    if (!p)
        return -1;
    if (m == ATLAS_OUT_HEADPHONES && o.active == ATLAS_OUT_SPEAKERS)
        snprintf(spk, sn, "%s", c->active_profile);
    profile = profile_for_port(c, p, m == ATLAS_OUT_SPEAKERS ? spk : NULL);
    if (strcmp(profile, c->active_profile)) {
        if (atlas_audio_set_card_profile(c->name, profile) != 0)
            return -1;
        atlas_msleep(900);
        if (atlas_audio_query_outputs(a) != 0 || !atlas_output_ports_find(a, &o))
            return -1;
    }
    if (o.active == m)
        return 0;
    return atlas_runl(NULL, 3000, "pactl", "set-sink-port", o.sink, m == ATLAS_OUT_HEADPHONES ? o.hp_port : o.spk_port,
                      NULL) == 0 ? 0 : -1;
}

/* Perfil de la tarjeta de la Hardware DB: 5.1 con altavoces, estéreo con
 * auriculares. target queda vacío si no hay nada que cambiar. */
static int card_switch(AtlasAudio *a, const HpConfig *cfg, AtlasOutputMode m, char *spk, size_t sn, char *target,
                       size_t tn)
{
    const AtlasCard *card = atlas_audio_card_by_alsa(a, cfg->card);
    int i;

    if (m == ATLAS_OUT_HEADPHONES) {
        /* recordar el perfil de altavoces actual para volver a él */
        if (card && strcmp(card->active_profile, cfg->hp_profile) && strcmp(card->active_profile, "off"))
            snprintf(spk, sn, "%s", card->active_profile);
        if (card_has_profile(card, cfg->hp_profile))
            snprintf(target, tn, "%s", cfg->hp_profile);
    } else {
        const char *want = spk[0] ? spk : cfg->spk_profile;
        if (card_has_profile(card, want))
            snprintf(target, tn, "%s", want);
    }
    if (!spk[0])
        snprintf(spk, sn, "%s", cfg->spk_profile);
    if (!card || !target[0] || !strcmp(card->active_profile, target))
        return 0;
    if (atlas_audio_set_card_profile(card->name, target) != 0) {
        fprintf(stderr, _("No pude cambiar el perfil de la tarjeta a %s\n"), target);
        return -1;
    }
    atlas_msleep(900);
    /* el sink cambia de nombre (…analog-stereo / …analog-surround-51): hacerlo predeterminado */
    if (atlas_audio_query(a) == 0)
        for (i = 0; i < a->nsinks; i++)
            if (!strcmp(a->sinks[i].card_name, card->name) && !a->sinks[i].is_monitor) {
                atlas_audio_set_default_sink(a->sinks[i].name);
                break;
            }
    return 0;
}

int atlas_output_set(AtlasOutputMode m, const char *reason)
{
    HpConfig cfg;
    AtlasAudio *a = malloc(sizeof(*a));
    char mode[32], spk[128], cur[128], target[128] = "";
    int rc, by_card;

    if (!a)
        return -1;
    by_card = load_config(&cfg) == 0;
    if (atlas_audio_query(a) != 0) {
        fprintf(stderr, _("pipewire-pulse no responde.\n"));
        free(a);
        return -1;
    }
    state_load(mode, sizeof(mode), spk, sizeof(spk));
    if (by_card) {
        rc = card_switch(a, &cfg, m, spk, sizeof(spk), target, sizeof(target));
    } else if ((rc = ports_switch(a, m, spk, sizeof(spk))) != 0) {
        fprintf(stderr, _("La salida en uso no tiene altavoces y auriculares entre los que elegir.\n"));
        free(a);
        return -1;
    }
    state_save(atlas_output_mode_name(m), spk, reason ? reason : "manual");

    /* reaplicar el perfil actual con las capas del nuevo modo (base de volumen incluida) */
    atlas_current_profile(cur, sizeof(cur));
    if (strcmp(cur, "ninguno"))
        atlas_apply_profile_id(cur, 1);
    else
        ppm_dsp_apply("volumes");
    /* 5.1 directo: solo con altavoces (puede reiniciar EasyEffects: antes de cargar el preset) */
    atlas_surround_output_changed(m);
    /* cada salida tiene su preset base y su corrección (sala o auriculares):
     * los presets de EasyEffects se rehacen con los del modo nuevo */
    if (atlas_tune_configured() || (atlas_conf_bool("eq.enabled") &&
                                    atlas_eq_easyeffects_state() != ATLAS_EE_MISSING))
        atlas_eq_correction_changed(0);
    /* la música en 5 altavoces solo tiene sentido con los altavoces */
    atlas_upmix_output_changed(m);

    if (!atlas_json_mode)
        printf(_("Salida: %s%s\n"), m == ATLAS_OUT_HEADPHONES ? _("auriculares") : _("altavoces"),
               !by_card || target[0] ? "" : _(" (perfil de tarjeta sin cambios)"));
    free(a);
    return rc;
}

/* ================================================================== jack */

static int read_jack(int card, const char *jack)
{
    char cards[16], name[160], *out = NULL, *p;
    int r = -1;

    if (card < 0 || !jack || !*jack)
        return -1;
    snprintf(cards, sizeof(cards), "%d", card);
    snprintf(name, sizeof(name), "iface=CARD,name=%s", jack);
    if (atlas_runl(&out, 2000, "amixer", "-c", cards, "cget", name, NULL) == 0 && out &&
        (p = strstr(out, ": values=")))
        r = !strncmp(p + 9, "on", 2) ? 1 : 0;
    free(out);
    return r;
}

static void notify_output(AtlasOutputMode m, const char *speakers)
{
    int hp = m == ATLAS_OUT_HEADPHONES;

    atlas_notify(hp ? "audio-headphones" : "audio-speakers", _("Salida de audio"), hp ? _("Auriculares") : speakers);
}

/* Pregunta en curso: una ventana aparte (atlas-audio --ask-output) que sale
 * con ASK_SPEAKERS o con 0 (auriculares, también si nadie contesta). */
#define ASK_SPEAKERS 10

static GPid ask_pid;

static void on_answer(GPid pid, gint status, gpointer data)
{
    int code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    AtlasOutputMode m = code == ASK_SPEAKERS ? ATLAS_OUT_SPEAKERS : ATLAS_OUT_HEADPHONES;
    (void)data;

    g_spawn_close_pid(pid);
    if (pid != ask_pid)   /* se desenchufaron antes de contestar */
        return;
    ask_pid = 0;
    if (code != 0 && code != ASK_SPEAKERS) {
        printf(_("no se pudo abrir la pregunta de los auriculares (código %d)\n"), code);
        fflush(stdout);
    }
    if (atlas_output_set(m, "jack") == 0 && code != 0 && code != ASK_SPEAKERS)
        notify_output(m, _("Altavoces"));
}

static int ask_start(const char *self_exe)
{
    char path[PATH_MAX + 16];
    const char *slash = self_exe ? strrchr(self_exe, '/') : NULL;
    char option[] = "--ask-output";
    char *argv[] = { path, option, NULL };

    atlas_display_ensure();
    snprintf(path, sizeof(path), "%.*satlas-audio", slash ? (int)(slash - self_exe + 1) : 0, slash ? self_exe : "");
    if (!g_spawn_async(NULL, argv, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_DO_NOT_REAP_CHILD | G_SPAWN_STDOUT_TO_DEV_NULL,
                       NULL, NULL, &ask_pid, NULL)) {
        ask_pid = 0;
        return -1;
    }
    g_child_watch_add(ask_pid, on_answer, NULL);
    return 0;
}

static void ask_cancel(void)
{
    if (ask_pid)
        kill(ask_pid, SIGTERM);
    ask_pid = 0;
}

static void log_jack(const char *name, int plugged)
{
    printf(_("jack de auriculares: %s → %s\n"), name, plugged ? _("conectado") : _("desconectado"));
    fflush(stdout);
}

/* Tarjeta manejada por puertos. WirePlumber ya cambia al enchufar: aquí se
 * pregunta y se ponen las capas y presets de la salida que quede. */
#define PORTS_LOST_MS 40000   /* más que el repaso de 30 s del daemon */

static void ports_tick(const char *self_exe)
{
    static int last = -2;
    static long long missing, lost;
    AtlasPortOutput o;
    int before = last, follow = atlas_conf_bool("output.follow_jack");

    if (missing && atlas_now_ms() - missing < 30000)
        return;
    missing = 0;
    if (!ports_query(&o)) {
        /* al enchufar, la salida puede desaparecer un momento: no olvidar aún
         * cómo estaba el jack, o el cambio pasaría sin preguntar */
        if (last != -2 && (!lost || atlas_now_ms() - lost < PORTS_LOST_MS)) {
            if (!lost)
                lost = atlas_now_ms();
            return;
        }
        lost = 0;
        missing = atlas_now_ms();
        last = -2;
        ask_cancel();
        return;
    }
    lost = 0;
    last = o.plugged;
    if (before != -2 && before != o.plugged && o.plugged >= 0 && follow) {
        log_jack(o.hp_port, o.plugged);
        ask_cancel();
        if (o.plugged && atlas_conf_bool("output.ask") && ask_start(self_exe) == 0)
            return;
        if (atlas_output_set(o.plugged ? ATLAS_OUT_HEADPHONES : ATLAS_OUT_SPEAKERS, "jack") == 0)
            notify_output(o.plugged ? ATLAS_OUT_HEADPHONES : ATLAS_OUT_SPEAKERS, _("Altavoces"));
        return;
    }
    /* cambiado desde otro programa (o antes de arrancar): seguir a la realidad */
    if (!ask_pid && o.active != atlas_output_mode())
        atlas_output_set(o.active, "port");
}

void atlas_output_tick(const char *self_exe)
{
    static HpConfig cfg;
    static long long loaded;
    static int last = -2;
    int j;

    /* la configuración se refresca cada minuto (evita consultar pactl cada tick) */
    if (!loaded || atlas_now_ms() - loaded > 60000) {
        if (load_config(&cfg) != 0)
            cfg.ok = 0;
        loaded = atlas_now_ms();
    }
    if (!cfg.ok) {
        ports_tick(self_exe);
        return;
    }
    if (!atlas_conf_bool("output.follow_jack"))
        return;
    j = read_jack(cfg.card, cfg.jack);
    if (j < 0)
        return;
    if (last == -2) {   /* primer valor: solo referencia, sin actuar */
        last = j;
        return;
    }
    if (j == last)
        return;
    last = j;
    log_jack(cfg.jack, j);
    if (atlas_output_set(j ? ATLAS_OUT_HEADPHONES : ATLAS_OUT_SPEAKERS, "jack") == 0)
        notify_output(j ? ATLAS_OUT_HEADPHONES : ATLAS_OUT_SPEAKERS, _("Altavoces 5.1"));
}

/* =============================================================== comando */

/* Lo que muestra `output status`, venga de la Hardware DB o de los puertos. */
typedef struct {
    AtlasOutputMode mode;
    const char *method;             /* card | ports | "" (no se puede elegir) */
    char jack[128];
    int plugged;
    char hp_profile[128];
} OutputStatus;

static void read_status(OutputStatus *st)
{
    HpConfig cfg;
    AtlasPortOutput po;

    memset(st, 0, sizeof(*st));
    st->mode = atlas_output_mode();
    st->method = "";
    st->plugged = -1;
    if (load_config(&cfg) == 0) {
        st->method = "card";
        st->plugged = read_jack(cfg.card, cfg.jack);
        snprintf(st->jack, sizeof(st->jack), "%s", cfg.jack);
        snprintf(st->hp_profile, sizeof(st->hp_profile), "%s", cfg.hp_profile);
    } else if (ports_query(&po)) {
        st->method = "ports";
        st->mode = po.active;   /* lo que suena de verdad, aunque lo cambiara otro programa */
        st->plugged = po.plugged;
        snprintf(st->jack, sizeof(st->jack), "%s", po.hp_port);
    }
}

static void print_status_json(const OutputStatus *st)
{
    JsonBuilder *b = json_builder_new();

    json_builder_begin_object(b);
    atlas_json_kv_str(b, "mode", atlas_output_mode_name(st->mode));
    atlas_json_kv_bool(b, "supported", *st->method != '\0');
    atlas_json_kv_str(b, "method", st->method);
    atlas_json_kv_str(b, "jack", st->jack);
    atlas_json_kv_int(b, "jack_state", st->plugged);
    atlas_json_kv_bool(b, "follow_jack", atlas_conf_bool("output.follow_jack"));
    atlas_json_kv_bool(b, "ask", atlas_conf_bool("output.ask"));
    atlas_json_kv_str(b, "headphones_card_profile", st->hp_profile);
    json_builder_end_object(b);
    atlas_json_print(b);
}

static void print_status(const OutputStatus *st)
{
    printf(_("Salida      : %s\n"), st->mode == ATLAS_OUT_HEADPHONES ? _("auriculares") : _("altavoces"));
    if (!*st->method) {
        puts(_("La salida en uso no tiene altavoces y auriculares entre los que elegir."));
        return;
    }
    printf(_("Jack        : %s = %s\n"), st->jack, st->plugged < 0 ? "?" : (st->plugged ? "on" : "off"));
    printf(_("Automático  : %s (reacciona al enchufar/desenchufar)\n"),
           atlas_conf_bool("output.follow_jack") ? _("sí") : _("no"));
    if (!strcmp(st->method, "ports"))
        printf(_("Preguntar   : %s (al enchufar los auriculares)\n"), atlas_conf_bool("output.ask") ? _("sí") : _("no"));
}

int atlas_cmd_output(int argc, char **argv)
{
    const char *sub = argc > 0 ? argv[0] : "status";
    OutputStatus st;

    if (!strcmp(sub, "speakers") || !strcmp(sub, "altavoces"))
        return atlas_output_set(ATLAS_OUT_SPEAKERS, "manual") == 0 ? 0 : 1;
    if (!strcmp(sub, "headphones") || !strcmp(sub, "auriculares"))
        return atlas_output_set(ATLAS_OUT_HEADPHONES, "manual") == 0 ? 0 : 1;
    if (strcmp(sub, "toggle") && strcmp(sub, "status")) {
        fprintf(stderr, _("Uso: audio-profile output [status|speakers|headphones|toggle]\n"));
        return 2;
    }
    read_status(&st);
    if (!strcmp(sub, "toggle"))
        return atlas_output_set(st.mode == ATLAS_OUT_HEADPHONES ? ATLAS_OUT_SPEAKERS : ATLAS_OUT_HEADPHONES,
                                "manual") == 0 ? 0 : 1;
    if (atlas_json_mode)
        print_status_json(&st);
    else
        print_status(&st);
    return 0;
}
