#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "atlas.h"
#include "atlas_i18n.h"
#include "atlas_auto.h"
#include "atlas_dsp.h"
#include "atlas_eq.h"
#include "atlas_health.h"
#include "atlas_hwdb.h"
#include "atlas_silence.h"
#include "atlas_rt.h"
#include "atlas_smartvol.h"

#include <json-glib/json-glib.h>
#include <limits.h>

/* Doctor: comprobaciones con nivel, detalle y comando de arreglo. */

typedef struct {
    const char *section;
    AtlasLevel level;
    char title[160];
    char detail[640];
    char fix[256];
} Check;

#define MAX_CHECKS 64
static Check checks[MAX_CHECKS];
static int nchecks;

static Check *add(const char *section, AtlasLevel lv, const char *title)
{
    Check *c;
    if (nchecks >= MAX_CHECKS)
        return &checks[MAX_CHECKS - 1];
    c = &checks[nchecks++];
    memset(c, 0, sizeof(*c));
    c->section = section;
    c->level = lv;
    snprintf(c->title, sizeof(c->title), "%s", title);
    return c;
}

static int count_lines(const char *text, const char *needle)
{
    int n = 0;
    const char *p = text;
    while (p && (p = strstr(p, needle))) {
        n++;
        p += strlen(needle);
    }
    return n;
}

static void check_kernel(void)
{
    char *out = NULL;
    int faults, suspends, dsp;
    Check *c;

    if (atlas_runl(&out, 8000, "journalctl", "-k", "-b", "--no-pager", "-o", "cat", NULL) != 0 || !out) {
        c = add(N_("kernel"), ATLAS_UNKNOWN, _("Registro del kernel"));
        snprintf(c->detail, sizeof(c->detail), _("journalctl -k no disponible (¿grupo systemd-journal?)"));
        free(out);
        return;
    }
    suspends = count_lines(out, "PM: suspend exit");
    dsp = count_lines(out, "ca0132 DSP downloaded and running");
    faults = 0;
    {
        char *line, *save = NULL;
        for (line = strtok_r(out, "\n", &save); line; line = strtok_r(NULL, "\n", &save))
            if (strstr(line, "snd_hda_intel") && strstr(line, "IO_PAGE_FAULT"))
                faults++;
    }
    c = add(N_("kernel"), ATLAS_OK, _("Suspensiones en este arranque"));
    snprintf(c->detail, sizeof(c->detail), _("%d reanudación(es); DSP CA0132 recargado %d vez/veces"),
             suspends, dsp);
    if (faults) {
        c = add(N_("kernel"), ATLAS_WARN, _("IO_PAGE_FAULT de la tarjeta de sonido"));
        snprintf(c->detail, sizeof(c->detail),
                 _("%d fallo(s) de página IOMMU de snd_hda_intel, normalmente justo al reanudar. "
                 "Es la huella de BUG-001: el DMA de la tarjeta queda apuntando a memoria no mapeada. "
                 "Atlas lo mitiga cerrando el PCM antes de suspender (watch)."), faults);
        snprintf(c->fix, sizeof(c->fix),
                 _("opcional: probar el parámetro de kernel iommu=pt o quitar pcie_aspm=force"));
    }
    free(out);
}

static void check_hwlock(void)
{
    char path[1024], vol[1024];
    const char *x = getenv("XDG_CONFIG_HOME"), *h = getenv("HOME");
    Check *c;

    snprintf(vol, sizeof(vol), "%s/hardware/ca0132/dsp/volumes.conf", atlas_config_dir());
    if (!atlas_file_exists(vol))
        return;   /* sin base de volumen importada no aplica */
    if (x && *x)
        snprintf(path, sizeof(path), "%s/wireplumber/wireplumber.conf.d/60-atlas-hw-mixer-lock.conf", x);
    else
        snprintf(path, sizeof(path), "%s/.config/wireplumber/wireplumber.conf.d/60-atlas-hw-mixer-lock.conf",
                 h ? h : "");
    if (atlas_file_exists(path)) {
        c = add(N_("audio"), ATLAS_OK, _("Base de volumen protegida"));
        snprintf(c->detail, sizeof(c->detail),
                 _("PipeWire usa volumen por software; el mezclador de hardware conserva tu base"));
    } else {
        c = add(N_("audio"), ATLAS_WARN, _("Base de volumen sin proteger"));
        snprintf(c->detail, sizeof(c->detail),
                 _("PipeWire reescribe Master/PCM/Front al reconstruir la tarjeta (suspensión, "
                 "recuperación, auriculares)"));
        snprintf(c->fix, sizeof(c->fix), _("audio-profile base hw-lock on"));
    }
}

static void check_watch(void)
{
    AtlasUnit u;
    Check *c;
    atlas_unit_query("audio-profile-watch.service", &u);
    if (u.loaded && !strcmp(u.active, "active")) {
        c = add(N_("bug-001"), ATLAS_OK, _("Daemon de suspensión"));
        snprintf(c->detail, sizeof(c->detail), _("audio-profile-watch.service activo"));
    } else {
        c = add(N_("bug-001"), ATLAS_WARN, _("Daemon de suspensión"));
        snprintf(c->detail, sizeof(c->detail), _("audio-profile-watch.service %s: el audio no se "
                 "protege al suspender"), u.loaded ? u.active : _("no instalado"));
        snprintf(c->fix, sizeof(c->fix), _("systemctl --user enable --now audio-profile-watch.service"));
    }
}

static void check_eq(void)
{
    int ee;
    Check *c;

    if (!atlas_conf_bool("eq.enabled"))
        return;
    ee = atlas_eq_easyeffects_state();
    c = add(N_("perfiles"), ee == ATLAS_EE_RUNNING ? ATLAS_OK : ATLAS_WARN, _("Ecualizador según lo que suena"));
    snprintf(c->detail, sizeof(c->detail), _("EasyEffects %s · preset base %s"), atlas_eq_easyeffects_text(ee),
             atlas_conf_get("eq.base_preset"));
    if (ee == ATLAS_EE_MISSING)
        snprintf(c->fix, sizeof(c->fix), _("sudo pacman -S easyeffects && audio-profile eq install"));
    else if (ee == ATLAS_EE_CLOSED)
        snprintf(c->fix, sizeof(c->fix), _("audio-profile ee autostart on"));
    else if (ee == ATLAS_EE_STUCK)
        snprintf(c->fix, sizeof(c->fix), _("audio-profile ee restart"));
}

/* Graves reforzados dos veces: X-Bass en el DSP de la tarjeta y un refuerzo
 * de graves en tu preset de EasyEffects. Suman, y el grave pierde definición. */
/* Valor de un control de la tarjeta; los enum, por su nombre ("Speakers", "5.1"). */
static const char *ctl_value(const AtlasDspState *st, const char *name)
{
    int i, k;

    for (i = 0; i < st->n; i++) {
        const AtlasDspControl *c = &st->c[i];
        if (strcmp(c->name, name))
            continue;
        if (!strcmp(c->type, "ENUMERATED")) {
            k = atoi(c->values);
            return k >= 0 && k < c->nitems ? c->items[k] : NULL;
        }
        return c->values;
    }
    return NULL;
}

/* Graves: subwoofer bien alimentado con altavoces y sin refuerzo doble. */
static void check_bass(void)
{
    AtlasDspState *st;
    char hw_id[64], hw_dir[PATH_MAX], cards[16], what[200], *out = NULL, *preset;
    const char *xbass, *outsel, *cfg, *xo, *xbx;
    int card;
    Check *c;

    if (atlas_dsp_target(&card, hw_id, sizeof(hw_id), hw_dir, sizeof(hw_dir)) != 0)
        return;
    st = calloc(1, sizeof(*st));
    snprintf(cards, sizeof(cards), "%d", card);
    if (!st || atlas_runl(&out, 5000, "amixer", "-c", cards, "contents", NULL) != 0) {
        free(out);
        free(st);
        return;
    }
    atlas_dsp_parse_contents(out, st);
    xbass = ctl_value(st, "FX: X-Bass Playback Switch");
    outsel = ctl_value(st, "Output Select");
    cfg = ctl_value(st, "Surround Channel Config");
    xo = ctl_value(st, "Bass Redirection Crossover");
    xbx = ctl_value(st, "FX: X-Bass Crossover Playback Volume");

    if (outsel && cfg && xo) {
        if (atlas_tune_bass_management(outsel, cfg, ctl_value(st, "Full-Range Front Speakers"),
                                       ctl_value(st, "Bass Redirection"), atol(xo), xbx ? atol(xbx) : atol(xo),
                                       what, sizeof(what))) {
            c = add(N_("perfiles"), ATLAS_WARN, _("Graves al subwoofer"));
            snprintf(c->detail, sizeof(c->detail), _("%s. Lo que no lleva canal LFE (la música estéreo) solo "
                     "llega al subwoofer si la tarjeta le redirige los graves de los satélites."), what);
            snprintf(c->fix, sizeof(c->fix), _("audio-profile dsp apply x530-graves-al-sub && audio-profile base save"));
        } else if (!strcmp(outsel, "Speakers") && strcmp(cfg, "2.0") && strcmp(cfg, "4.0")) {
            c = add(N_("perfiles"), ATLAS_OK, _("Graves al subwoofer"));
            snprintf(c->detail, sizeof(c->detail), _("satélites como no full-range, redirección a %d Hz"),
                     atlas_tune_xover_hz(atol(xo)));
        }
    }

    if (atlas_conf_bool("eq.enabled") && xbass) {
        int eff = atlas_tune_xbass_effective(xbass, outsel, cfg);
        preset = atlas_eq_read_preset(atlas_conf_get("eq.base_preset"));
        if (atlas_tune_bass_stacked(eff ? "on" : "off", preset, what, sizeof(what))) {
            c = add(N_("perfiles"), ATLAS_WARN, _("Graves reforzados dos veces"));
            snprintf(c->detail, sizeof(c->detail), _("X-Bass (tarjeta) y %s (preset %s de EasyEffects) suben los "
                     "graves a la vez: se suman y el grave pierde definición. Deja solo uno."),
                     what, atlas_conf_get("eq.base_preset"));
            snprintf(c->fix, sizeof(c->fix), _("audio-profile dsp set \"FX: X-Bass Playback Switch\" off"));
        } else {
            c = add(N_("perfiles"), ATLAS_OK, _("Refuerzo de graves"));
            snprintf(c->detail, sizeof(c->detail), "%s", eff ? _("solo X-Bass de la tarjeta (EasyEffects no los refuerza)")
                     : !strncmp(xbass, "on", 2) ? _("X-Bass no actúa con altavoces 5.1 (el driver lo apaga): "
                                                  "un solo refuerzo")
                                                : _("X-Bass apagado: un solo refuerzo"));
        }
        free(preset);
    }
    free(out);
    free(st);
}

static void check_history(void)
{
    char path[1024], *data, *last = NULL, *line, *save = NULL;
    int total = 0, resume = 0, resume_ok = 0, resume_noaction = 0;
    Check *c;

    snprintf(path, sizeof(path), "%s/history.jsonl", atlas_state_dir());
    data = atlas_read_file(path, 8 << 20);
    if (!data) {
        c = add(N_("bug-001"), ATLAS_UNKNOWN, _("Evidencia de ciclos de suspensión"));
        snprintf(c->detail, sizeof(c->detail), _("sin historial todavía; se registrará cada reanudación"));
        return;
    }
    for (line = strtok_r(data, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        total++;
        last = line;
        if (strstr(line, "\"trigger\" : \"resume\"") || strstr(line, "\"trigger\":\"resume\"")) {
            resume++;
            if (strstr(line, "\"final_ok\" : true") || strstr(line, "\"final_ok\":true"))
                resume_ok++;
            if (strstr(line, "\"steps\" : [ ]") || strstr(line, "\"steps\" : []") ||
                strstr(line, "\"steps\":[]"))
                resume_noaction++;
        }
    }
    c = add(N_("bug-001"), resume && resume_ok < resume ? ATLAS_WARN : (resume ? ATLAS_OK : ATLAS_UNKNOWN),
            _("Evidencia de ciclos de suspensión"));
    snprintf(c->detail, sizeof(c->detail),
             _("%d reanudación(es) registradas: %d con audio sano al final, %d sin necesitar acción. "
             "Criterio de cierre de BUG-001: varios ciclos seguidos sanos sin acción"),
             resume, resume_ok, resume_noaction);
    if (resume == 0)
        snprintf(c->fix, sizeof(c->fix), _("suspende y reanuda el equipo; luego: audio-profile history"));
    (void)last;
    (void)total;
    free(data);
}

static void check_clock(void)
{
    AtlasClock k;
    Check *c;
    char prof[128];

    if (atlas_clock_query(&k) != 0) {
        c = add(N_("pipewire"), ATLAS_WARN, _("Reloj de PipeWire"));
        snprintf(c->detail, sizeof(c->detail), _("pw-metadata no responde"));
        return;
    }
    atlas_current_profile(prof, sizeof(prof));
    c = add(N_("pipewire"), ATLAS_OK, _("Reloj de PipeWire"));
    {
        char fr[64], fq[64];
        snprintf(fr, sizeof(fr), "%s", _("automático"));
        snprintf(fq, sizeof(fq), "%s", _("automático"));
        if (k.force_rate)
            snprintf(fr, sizeof(fr), _("forzado a %d"), k.force_rate);
        if (k.force_quantum)
            snprintf(fq, sizeof(fq), _("forzado a %d"), k.force_quantum);
        snprintf(c->detail, sizeof(c->detail),
                 _("rate %s (base %d), quantum %s (base %d), permitidos %s · perfil %s"),
                 fr, k.rate, fq, k.quantum, k.allowed_rates[0] ? k.allowed_rates : "?", prof);
    }
    if (k.force_rate && k.allowed_rates[0]) {
        char r[16];
        snprintf(r, sizeof(r), "%d", k.force_rate);
        if (!strstr(k.allowed_rates, r)) {
            c->level = ATLAS_WARN;
            snprintf(c->fix, sizeof(c->fix), _("audio-profile reset"));
        }
    }
    if (k.force_quantum && (k.force_quantum < k.min_quantum || k.force_quantum > k.max_quantum)) {
        c->level = ATLAS_WARN;
        snprintf(c->fix, sizeof(c->fix), _("quantum forzado fuera de [%d, %d]: audio-profile reset"),
                 k.min_quantum, k.max_quantum);
    }
}

static void check_hardware_db(void)
{
    AtlasHwDb *db = malloc(sizeof(*db));
    AtlasHwDevice devs[32];
    int n, i;

    if (!db)
        return;
    atlas_hwdb_load(db);
    n = atlas_hw_discover(devs, 32);
    for (i = 0; i < db->nerrors; i++) {
        Check *c = add(N_("hardware"), ATLAS_WARN, _("Hardware DB"));
        snprintf(c->detail, sizeof(c->detail), "%s", db->errors[i]);
        snprintf(c->fix, sizeof(c->fix), _("audio-profile hardware-validate"));
    }
    for (i = 0; i < n; i++) {
        const AtlasHwEntry *e, *e2;
        AtlasMatchResult r = atlas_hwdb_match(db, &devs[i], &e, &e2);
        Check *c;
        char title[160];
        snprintf(title, sizeof(title), _("Tarjeta %d · %s"), devs[i].alsa_card,
                 devs[i].codec[0] ? devs[i].codec : devs[i].longname);
        switch (r) {
        case ATLAS_MATCH_UNIQUE: {
            char kb[1024], *s;
            c = add(N_("hardware"), ATLAS_OK, title);
            snprintf(c->detail, sizeof(c->detail), _("registrada como '%s' (%s)"), e->id, devs[i].stable_key);
            snprintf(kb, sizeof(kb), "%s/known_bugs.json", e->dir);
            if ((s = atlas_read_file(kb, 1 << 16))) {
                int nb = count_lines(s, "\"id\"") + count_lines(s, "\"notes\"");
                if (nb)
                    snprintf(c->detail + strlen(c->detail), sizeof(c->detail) - strlen(c->detail),
                             _(" · %d aviso(s) conocidos: audio-profile hardware-info %s"), nb, e->id);
                free(s);
            }
            break;
        }
        case ATLAS_MATCH_PARTIAL:
            c = add(N_("hardware"), ATLAS_WARN, title);
            snprintf(c->detail, sizeof(c->detail), _("parecida a '%s' pero no idéntica (%s)"), e->id,
                     devs[i].stable_key);
            snprintf(c->fix, sizeof(c->fix), _("audio-profile hardware-register %d --link %s   o   --new"),
                     devs[i].alsa_card, e->id);
            break;
        case ATLAS_MATCH_AMBIGUOUS:
            c = add(N_("hardware"), ATLAS_FAIL, title);
            snprintf(c->detail, sizeof(c->detail), _("coincide con '%s' y '%s'"), e->id, e2 ? e2->id : "?");
            snprintf(c->fix, sizeof(c->fix), _("audio-profile hardware-validate"));
            break;
        default:
            c = add(N_("hardware"), ATLAS_UNKNOWN, title);
            snprintf(c->detail, sizeof(c->detail), _("no registrada (%s)"), devs[i].stable_key);
            snprintf(c->fix, sizeof(c->fix), _("audio-profile hardware-register %d"), devs[i].alsa_card);
            break;
        }
        if (devs[i].missing[0]) {
            c = add(N_("hardware"), ATLAS_WARN, title);
            snprintf(c->detail, sizeof(c->detail), _("no se pudieron leer: %s"), devs[i].missing);
            snprintf(c->fix, sizeof(c->fix), _("udevadm info -a /sys/class/sound/card%d | head -40"),
                     devs[i].alsa_card);
        }
    }
    free(db);
}

static void check_failed_units(void)
{
    char *out = NULL;
    Check *c;
    if (atlas_runl(&out, 4000, "systemctl", "--user", "--failed", "--plain", "--no-legend", NULL) != 0) {
        free(out);
        return;
    }
    if (out && out[0]) {
        char *p;
        for (p = out; *p; p++)
            if (*p == '\n')
                *p = ';';
        c = add(N_("servicios"), ATLAS_WARN, _("Unidades de usuario fallidas"));
        snprintf(c->detail, sizeof(c->detail), "%s", out);
        snprintf(c->fix, sizeof(c->fix), _("systemctl --user --failed"));
    }
    free(out);
}

/*
 * hw_ptr avanzando no basta: la tarjeta puede reproducir y sacar silencio
 * digital (chip mudo al volver de la VM, 13-12-2026). Se escucha What U Hear;
 * el tono de prueba solo se usa si algo debería estar sonando y no suena.
 */
static void check_real_output(const AtlasHealth *h)
{
    static const AtlasLevel level_of[] = {
        [ATLAS_OUT_SOUND] = ATLAS_OK,          [ATLAS_OUT_MUTE_CHIP] = ATLAS_FAIL,
        [ATLAS_OUT_QUIET] = ATLAS_UNKNOWN,     [ATLAS_OUT_VOLUME_ZERO] = ATLAS_WARN,
        [ATLAS_OUT_UNMEASURABLE] = ATLAS_UNKNOWN,
    };
    AtlasOutputCheck r;
    Check *c;

    atlas_output_check(h->audio.playback_streams_active > 0, &r);
    c = add(N_("audio"), level_of[r.verdict], _("Sonido real en la salida (What U Hear)"));
    snprintf(c->detail, sizeof(c->detail), "%s", r.detail);
    if (r.verdict == ATLAS_OUT_MUTE_CHIP)
        snprintf(c->fix, sizeof(c->fix), _("audio-profile card-reset"));
    else if (r.verdict == ATLAS_OUT_VOLUME_ZERO)
        snprintf(c->fix, sizeof(c->fix), "pactl set-sink-mute @DEFAULT_SINK@ 0 && "
                 "pactl set-sink-volume @DEFAULT_SINK@ 80%%");
    else if (r.verdict != ATLAS_OUT_SOUND)
        snprintf(c->fix, sizeof(c->fix), _("audio-profile card-check   (o test-tone para oírlo tú)"));
}

/*
 * Tiempo real (22-12-2026): sin él, la música y la voz del micrófono se
 * entrecortan en cuanto el equipo trabaja pesado.
 */
static void check_realtime(void)
{
    AtlasRtUser u[ATLAS_RT_MAX_USERS];
    char stale[512], fix[512], ok_list[400] = "";
    int n = atlas_rt_users(u, ATLAS_RT_MAX_USERS), i, bad = 0;
    Check *c;

    atlas_rt_stale_confs(stale, sizeof(stale));
    atlas_rt_fix_hint(stale, fix, sizeof(fix));
    for (i = 0; i < n; i++) {
        char t[160];
        if (u[i].rt == 1) {
            size_t l = strlen(ok_list);
            if (!strstr(ok_list, u[i].binary))
                snprintf(ok_list + l, sizeof(ok_list) - l, "%s%s%s", l ? ", " : "", u[i].binary,
                         u[i].via[0] ? _(" (vía pipewire-pulse)") : "");
            continue;
        }
        if (u[i].rt < 0)
            continue;
        bad++;
        snprintf(t, sizeof(t), "Tiempo real: %s", u[i].binary);
        c = add(N_("tiempo real"), ATLAS_WARN, t);
        snprintf(c->detail, sizeof(c->detail),
                 _("%s procesa %s SIN prioridad de tiempo real (pid %d%s%s). Debes activarlo: cuando el "
                 "equipo trabaje pesado, el sonido se va a entrecortar%s."),
                 u[i].via[0] ? u[i].via : u[i].binary, u[i].mic ? _("el audio y la voz del micrófono") : _("el audio"),
                 u[i].pid, u[i].via[0] ? _(", lo usa ") : "", u[i].via[0] ? u[i].binary : "",
                 u[i].mic ? _(" y en las llamadas la otra persona te oirá a trozos") : "");
        snprintf(c->fix, sizeof(c->fix), "%s", fix);
    }
    if (!bad) {
        c = add(N_("tiempo real"), ATLAS_OK, _("Audio en tiempo real"));
        snprintf(c->detail, sizeof(c->detail), "%s", ok_list[0] ? ok_list : _("nada usando el audio ahora"));
    }
    if (stale[0]) {
        c = add(N_("tiempo real"), ATLAS_WARN, _("Configuración vieja de PipeWire"));
        snprintf(c->detail, sizeof(c->detail), _("%s no carga el módulo de tiempo real: los programas que la usen "
                 "procesarán el audio con prioridad normal"), stale);
        snprintf(c->fix, sizeof(c->fix), "%s", fix);
    }
}

/* Smart Volume: quién nivela (el chip o el software) y si el preset cargado
 * en EasyEffects lleva las etapas del software. */
static void check_smartvol(void)
{
    const char *home = getenv("HOME");
    char rc[PATH_MAX], name[128] = "", path[PATH_MAX + 160], *txt, *l;
    int card;
    AtlasSvEngine e = atlas_sv_engine(&card);
    Check *c;

    if (!atlas_conf_bool("smartvol.enabled")) {
        c = add(N_("smart volume"), ATLAS_OK, _("Smart Volume apagado"));
        snprintf(c->detail, sizeof(c->detail), _("nadie nivela la mezcla (lo apagaste tú)"));
        snprintf(c->fix, sizeof(c->fix), _("para encenderlo: audio-profile smartvol on"));
        return;
    }
    if (e == ATLAS_SV_ENGINE_HW) {
        c = add(N_("smart volume"), ATLAS_OK, _("Smart Volume: el de la tarjeta"));
        snprintf(c->detail, sizeof(c->detail), _("lo hace el chip de la tarjeta %d; el de software está en pausa "
                 "para no sumar dos"), card);
        return;
    }
    /* EasyEffects en vivo; si no contesta, lo último que guardó en su configuración */
    if (atlas_sv_loaded_preset(name, sizeof(name)) != 0) {
        snprintf(rc, sizeof(rc), "%s/.config/easyeffects/db/easyeffectsrc", home ? home : "");
        if ((txt = atlas_read_file(rc, 1 << 16))) {
            if ((l = strstr(txt, "lastLoadedOutputPreset="))) {
                l += strlen("lastLoadedOutputPreset=");
                snprintf(name, sizeof(name), "%.*s", (int)strcspn(l, "\n"), l);
            }
            free(txt);
        }
    }
    snprintf(path, sizeof(path), "%s/.local/share/easyeffects/output/%s.json", home ? home : "", name);
    txt = name[0] && !strchr(name, '/') ? atlas_read_file(path, 4 << 20) : NULL;
    if (txt && strstr(txt, "\"" ATLAS_SV_UP "\"")) {
        c = add(N_("smart volume"), ATLAS_OK, _("Smart Volume por software"));
        snprintf(c->detail, sizeof(c->detail), _("nivela la mezcla en EasyEffects (preset %s, modo %s)"), name,
                 atlas_conf_get("smartvol.mode"));
    } else {
        c = add(N_("smart volume"), ATLAS_WARN, _("Smart Volume por software sin actuar"));
        snprintf(c->detail, sizeof(c->detail), _("el preset cargado en EasyEffects (%s) no es de Atlas: no lleva "
                 "el nivelador"), name[0] ? name : _("ninguno"));
        snprintf(c->fix, sizeof(c->fix), _("deja que Atlas elija el preset (audio-profile eq on) o carga uno Atlas_*"));
    }
    free(txt);
}

/* Preset de entrada que está cargado en EasyEffects ("" si no se sabe). */
static int ee_input_preset(char *name, size_t nn, char *path, size_t pn)
{
    const char *home = getenv("HOME");
    char rc[PATH_MAX], *txt, *l;
    static const char *const dirs[] = { "%s/.local/share/easyeffects/input/%s.json",
                                        "%s/.config/easyeffects/input/%s.json", NULL };
    int i;

    name[0] = path[0] = '\0';
    snprintf(rc, sizeof(rc), "%s/.config/easyeffects/db/easyeffectsrc", home ? home : "");
    if (!(txt = atlas_read_file(rc, 1 << 16)))
        return 0;
    if ((l = strstr(txt, "lastLoadedInputPreset="))) {
        l += strlen("lastLoadedInputPreset=");
        snprintf(name, nn, "%.*s", (int)strcspn(l, "\n"), l);
    }
    free(txt);
    if (!name[0] || strchr(name, '/'))
        return 0;
    for (i = 0; dirs[i]; i++) {
        snprintf(path, pn, dirs[i], home ? home : "", name);
        if (access(path, R_OK) == 0)
            return 1;
    }
    path[0] = '\0';
    return 0;
}

/* Líneas del registro de un proceso (el EasyEffects abierto ahora: lo de
 * antes de reiniciarlo, ya arreglado, no cuenta). -1 si no está abierto. */
static int journal_count_pid(const char *comm, const char *grep)
{
    char *out = NULL, match[32];
    int n = 0;
    const char *p;
    char *pidtxt = NULL;
    int pid;
    if (atlas_runl(&pidtxt, 3000, "pgrep", "-x", "-u", getenv("USER") ? getenv("USER") : "", comm, NULL) != 0 ||
        !pidtxt || (pid = atoi(pidtxt)) <= 0) {
        free(pidtxt);
        return -1;
    }
    free(pidtxt);
    snprintf(match, sizeof(match), "_PID=%d", pid);
    if (atlas_runl(&out, 6000, "journalctl", "--user", match, "--since", "-7d", "-o", "cat", "-q",
                   "--no-pager", "-g", grep, NULL) == 0 && out)
        for (p = out; *p; p++)
            n += *p == '\n';
    free(out);
    return n;
}

static void check_mic_preset(void)
{
    char name[128], path[PATH_MAX], detail[400], fix[200], *json;
    int r, under;
    Check *c;

    if (!ee_input_preset(name, sizeof(name), path, sizeof(path)))
        return;
    json = atlas_read_file(path, 1 << 20);
    r = atlas_rt_mic_preset_check(json, detail, sizeof(detail), fix, sizeof(fix));
    if (r > 0) {
        c = add(N_("micrófono"), ATLAS_WARN, _("Preset del micrófono borra la voz"));
        snprintf(c->detail, sizeof(c->detail), _("%s: %s. En las llamadas la otra persona oye cortes."), name, detail);
        snprintf(c->fix, sizeof(c->fix), _("EasyEffects → Entrada → %s: %s"), name, fix);
    } else if (r == 0) {
        c = add(N_("micrófono"), ATLAS_OK, _("Preset del micrófono"));
        snprintf(c->detail, sizeof(c->detail), _("%s: no corta la voz suave"), name);
    }
    /* DeepFilterNet necesita mucha CPU: si no da abasto, la voz sale a trozos */
    if (json && strstr(json, "deepfilternet")) {
        under = journal_count_pid("easyeffects", "Underrun detected");
        if (atlas_rt_dfn_underruns_bad(under)) {
            c = add(N_("micrófono"), ATLAS_WARN, _("DeepFilterNet no da abasto"));
            snprintf(c->detail, sizeof(c->detail), _("se quedó atrás %d veces desde que se abrió EasyEffects "
                     "(Underrun detected): en esos momentos la voz se corta"), under);
            snprintf(c->fix, sizeof(c->fix), _("si la otra persona oye cortes, quita DeepFilterNet del preset %s y "
                     "deja que la llamada (WebRTC) quite el ruido"), name);
        }
    }
    free(json);
}

/* Micrófonos con la ganancia al máximo: en los USB (C920) el volumen de
 * PipeWire mueve la ganancia analógica y al 100 % el conversor satura. */
static void check_mic_gain(void)
{
    char *json = NULL;
    JsonParser *p;
    guint i;
    Check *c;

    if (atlas_runl(&json, 4000, "pactl", "-f", "json", "list", "sources", NULL) != 0) {
        free(json);
        return;
    }
    p = json_parser_new();
    if (json_parser_load_from_data(p, json, -1, NULL) && JSON_NODE_HOLDS_ARRAY(json_parser_get_root(p))) {
        JsonArray *arr = json_node_get_array(json_parser_get_root(p));
        for (i = 0; i < json_array_get_length(arr); i++) {
            JsonObject *o = json_array_get_object_element(arr, i), *v, *ch;
            const char *name = json_object_has_member(o, "name") ? json_object_get_string_member(o, "name") : "";
            const char *desc = json_object_has_member(o, "description")
                                   ? json_object_get_string_member(o, "description") : name;
            GList *keys;
            int pct = -1;
            if (!name || strncmp(name, "alsa_input.", 11))
                continue;   /* monitores, EasyEffects y otros virtuales no */
            v = json_object_has_member(o, "volume") ? json_object_get_object_member(o, "volume") : NULL;
            if (!v)
                continue;
            keys = json_object_get_members(v);
            if (keys && (ch = json_object_get_object_member(v, keys->data)) &&
                json_object_has_member(ch, "value_percent"))
                pct = atoi(json_object_get_string_member(ch, "value_percent"));
            g_list_free(keys);
            if (pct < 0)
                continue;
            c = add(N_("micrófono"), pct >= 90 ? ATLAS_WARN : ATLAS_OK, desc ? desc : name);
            if (pct >= 90) {
                snprintf(c->detail, sizeof(c->detail), _("ganancia al %d %%: con la voz alta el micrófono satura y "
                         "la otra persona te oye distorsionado"), pct);
                snprintf(c->fix, sizeof(c->fix), _("pactl set-source-volume %s 63%%   (en %%, no en dB: los dB son relativos)"),
                         name);
            } else {
                snprintf(c->detail, sizeof(c->detail), _("ganancia al %d %%"), pct);
            }
        }
    }
    g_object_unref(p);
    free(json);
}

static void check_services(const AtlasHealth *h)
{
    Check *c;
    int i;

    for (i = 0; i < h->nunits; i++) {
        c = add(N_("servicios"), strcmp(h->units[i].active, "active") ? ATLAS_FAIL : ATLAS_OK, h->units[i].unit);
        snprintf(c->detail, sizeof(c->detail), "%s (%s)", h->units[i].active, h->units[i].sub);
        if (c->level == ATLAS_FAIL)
            snprintf(c->fix, sizeof(c->fix), _("audio-profile recover"));
    }
    for (i = 0; i < h->nportals; i++) {
        int okp = !strcmp(h->portals[i].active, "active");
        c = add(N_("servicios"), okp ? ATLAS_OK : ATLAS_WARN, h->portals[i].unit);
        snprintf(c->detail, sizeof(c->detail), _("%s%s%s — se cae cuando PipeWire se detiene; "
                 "afecta a compartir pantalla, no al sonido"), h->portals[i].active,
                 h->portals[i].result[0] ? " · " : "", h->portals[i].result);
        if (!okp)
            snprintf(c->fix, sizeof(c->fix), _("systemctl --user reset-failed %s && systemctl --user restart %s"),
                     h->portals[i].unit, h->portals[i].unit);
    }
}

static void check_audio(const AtlasHealth *h)
{
    Check *c;

    c = add(N_("audio"), h->connection, _("Conexión (pipewire-pulse y sink por defecto)"));
    snprintf(c->detail, sizeof(c->detail), "%s", h->connection_detail);
    if (h->connection == ATLAS_FAIL)
        snprintf(c->fix, sizeof(c->fix), _("audio-profile recover"));

    c = add(N_("audio"), h->hardware, _("Reproducción en hardware (sonda hw_ptr)"));
    snprintf(c->detail, sizeof(c->detail), "%s", h->hardware_detail);
    if (h->hardware == ATLAS_FAIL)
        snprintf(c->fix, sizeof(c->fix), _("audio-profile recover"));
}

static void check_auto_profiles(void)
{
    AtlasAutoState as;
    Check *c;

    atlas_auto_state_load(&as);
    c = add(N_("perfiles"), ATLAS_OK, _("Perfiles automáticos"));
    snprintf(c->detail, sizeof(c->detail), _("%s%s · actual %s"), as.enabled ? "activados" : "desactivados",
             as.manual_lock ? _(" (en pausa por selección manual)") : "", as.current[0] ? as.current : "-");
    if (as.manual_lock)
        snprintf(c->fix, sizeof(c->fix), _("audio-profile auto on"));
}

static void print_json(const AtlasHealth *h, int fails, int warns)
{
    JsonBuilder *b = json_builder_new();
    int i;

    json_builder_begin_object(b);
    atlas_json_kv_int(b, "fails", fails);
    atlas_json_kv_int(b, "warnings", warns);
    json_builder_set_member_name(b, "checks");
    json_builder_begin_array(b);
    for (i = 0; i < nchecks; i++) {
        json_builder_begin_object(b);
        atlas_json_kv_str(b, "section", checks[i].section);
        atlas_json_kv_str(b, "level", atlas_level_name(checks[i].level));
        atlas_json_kv_str(b, "title", checks[i].title);
        atlas_json_kv_str(b, "detail", checks[i].detail);
        atlas_json_kv_str(b, "fix", checks[i].fix);
        json_builder_end_object(b);
    }
    json_builder_end_array(b);
    json_builder_set_member_name(b, "health");
    atlas_health_json(b, h);
    json_builder_end_object(b);
    atlas_json_print(b);
}

static void print_text(int fails, int warns)
{
    const char *last = "";
    int i;

    puts(_("Project Atlas · Doctor"));
    puts("======================");
    for (i = 0; i < nchecks; i++) {
        if (strcmp(last, checks[i].section)) {
            printf("\n[%s]\n", _(checks[i].section));
            last = checks[i].section;
        }
        printf("  %s %s\n", atlas_level_icon(checks[i].level), checks[i].title);
        if (checks[i].detail[0])
            printf("      %s\n", checks[i].detail);
        if (checks[i].fix[0])
            printf("      → %s\n", checks[i].fix);
    }
    printf(_("\nResumen: %d fallo(s), %d advertencia(s)\n"), fails, warns);
}

int atlas_cmd_doctor(void)
{
    AtlasHealth *h = malloc(sizeof(*h));
    int i, fails = 0, warns = 0;

    if (!h)
        return 2;
    nchecks = 0;
    atlas_health_check(h, 1);

    check_services(h);
    check_failed_units();
    check_audio(h);
    check_real_output(h);
    check_hwlock();
    check_clock();
    check_hardware_db();
    check_kernel();
    check_watch();
    check_eq();
    check_bass();
    check_history();
    check_realtime();
    check_smartvol();
    check_mic_preset();
    check_mic_gain();
    check_auto_profiles();

    for (i = 0; i < nchecks; i++) {
        if (checks[i].level == ATLAS_FAIL)
            fails++;
        else if (checks[i].level == ATLAS_WARN)
            warns++;
    }

    if (atlas_json_mode)
        print_json(h, fails, warns);
    else
        print_text(fails, warns);
    free(h);
    return fails ? 1 : 0;
}
