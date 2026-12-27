#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "atlas.h"
#include "atlas_auto.h"
#include "atlas_base.h"
#include "atlas_output.h"
#include "atlas_steam.h"
#include "atlas_eq.h"
#include "atlas_nowplaying.h"
#include "atlas_dsp.h"
#include "atlas_ee.h"
#include "atlas_smartvol.h"
#include "atlas_deps.h"
#include "atlas_i18n.h"
#include "atlas_speakers.h"
#include "atlas_transfer.h"
#include "atlas_health.h"
#include "atlas_hwdb.h"
#include "atlas_recover.h"
#include "atlas_silence.h"
#include "atlas_watch.h"

#include "backup.h"
#include "latency.h"
#include "monitor.h"
#include "pipewire_cmd.h"
#include "profile.h"
#include "profile_apply.h"
#include "status.h"

#include "ppm_alsa_preset.h"
#include "ppm_context.h"
#include "ppm_control.h"
#include "ppm_default.h"
#include "ppm_device.h"
#include "ppm_graph.h"
#include "ppm_link.h"
#include "ppm_node.h"
#include "ppm_port.h"
#include "ppm_profile_state.h"
#include "ppm_volume.h"
#include "ppm_wp_core.h"
#include "ppm_wp_objects.h"

static void usage(void)
{
    puts("Project Atlas · audio-profile " ATLAS_VERSION);
    puts("");
    puts(_("Diagnóstico y recuperación"));
    puts(_("  status [--probe]          estado: servicios, conexión, hardware"));
    puts(_("  check                     sonda funcional (0 sano · 1 fallo · 2 sin verificar)"));
    puts(_("  doctor                    diagnóstico completo con comandos de arreglo"));
    puts(_("  recover [--dry-run] [--force] [--confirm] [--max-level 1-3]"));
    puts(_("                            recuperación escalonada y verificada"));
    puts(_("  test-tone [--sink S]      tono suave para confirmar que se oye"));
    puts(_("  card-check [--json]       ¿sale sonido de verdad? (What U Hear; detecta el chip mudo)"));
    puts(_("  card-reset [--yes]        reiniciar la tarjeta muda (reset PCI; pide contraseña)"));
    puts(_("  report                    informe de evidencia"));
    puts(_("  history [-n N]            historial de recuperaciones/reanudaciones"));
    puts(_("  watch [--simulate-resume] daemon: protección al suspender + perfiles automáticos"));
    puts("");
    puts(_("Perfiles"));
    puts(_("  list                      perfiles disponibles"));
    puts(_("  show <perfil>             ver un perfil"));
    puts(_("  apply <perfil>            aplicar (pausa el modo automático)"));
    puts(_("  reset                     quitar rate/quantum forzados"));
    puts(_("  auto [status|on|off|once|rules|assign <perfil> <cond...>]"));
    puts(_("  steam-genre <appid> [--refresh]   clase del juego para el modo automático"));
    puts(_("  eq [status|on|off|install|base|online|why|families]   ecualizador según lo que suena"));
    puts(_("  genre-lookup <artista>    género de un artista en internet (MusicBrainz/iTunes)"));
    puts(_("  output [status|speakers|headphones|toggle]   altavoces 5.1 / auriculares"));
    puts(_("  speakers test <fl|fr|fc|lfe|rl|rr|all> · sweep · level [rear|center|lfe <dB>]"));
    puts(_("                            asistente de altavoces: ruido por altavoz y niveles"));
    puts(_("  upmix [status|on|off|mode suave|fiesta]   música en los 5 altavoces"));
    puts(_("  surround [status|on|off|add|remove <programa>]   5.1 directo para vídeo y juegos"));
    puts(_("  duck [status|on|off|level <%>|games on|off]  bajar música y juegos durante llamadas y vídeos"));
    puts(_("  smartvol [status|on|off|mode normal|loud|night|level 0-100|engine auto|software]"));
    puts(_("                       nivelador de la mezcla: el del chip o, sin él, por software"));
    puts(_("  night [status|on|off|hours <inicio> <fin>]   perfil de noche por horario"));
    puts(_("  ee [status|check|restart|autostart|launcher|watchdog]   EasyEffects (arranque y vigilancia)"));
    puts(_("  remote [status|on|off|new-key]   control desde el móvil (red local, con clave)"));
    puts(_("  tray [status|on|off]      icono en la bandeja"));
    puts(_("  settings export|import <archivo.tar.gz>   llevar tus ajustes a otro PC"));
    puts(_("  save <nombre> | load <nombre>   instantáneas completas del usuario"));
    puts("");
    puts(_("Base de volumen (se mantiene con todos los perfiles)"));
    puts(_("  base import [archivo]     importar tu asound.state (def. ~/.config/asound.state)"));
    puts(_("  base save                 guardar los volúmenes actuales como base"));
    puts(_("  base show | base apply"));
    puts("");
    puts(_("DSP de la tarjeta"));
    puts(_("  dsp [get]                 controles actuales"));
    puts(_("  dsp presets               presets de la tarjeta"));
    puts(_("  dsp apply <preset>        aplicar preset"));
    puts(_("  dsp set \"<control>\" <v>   cambiar un control (se guarda como cambio tuyo)"));
    puts(_("  dsp reset                 volver a los ajustes de fábrica del perfil"));
    puts(_("  dsp save <nombre>         guardar efectos actuales como preset"));
    puts(_("  alsa-save <nombre> [--card ID] [--force]"));
    puts("");
    puts(_("Hardware"));
    puts(_("  devices                   tarjetas + Hardware DB"));
    puts(_("  hardware-info <id|n>      ficha de la Hardware DB"));
    puts(_("  hardware-register <n|all> [--id X] [--new] [--link id] [--dry-run]"));
    puts(_("  hardware-validate         validar JSON, enlaces y presets"));
    puts("");
    puts(_("Grafo (bajo nivel)"));
    puts(_("  sinks | sources | streams | ports | links | graph"));
    puts(_("  move <stream> <sink> · default-sink <s> · default-source <s>"));
    puts(_("  volume <target> <0-100> · mute <target> <on|off>"));
    puts(_("  latency · monitor · backup · wp-info · wp-objects · ca0132-optimal"));
    puts("");
    puts(_("Opciones globales: --json (salida para scripts/GUI), --quiet"));
}

static int open_registry(PpmContext *ctx)
{
    if (ppm_context_open(ctx) != 0) {
        puts(_("No pude conectar con PipeWire."));
        return -1;
    }
    ppm_context_roundtrip(ctx);
    return 0;
}

typedef void (*DumpFn)(void);

static int with_registry(DumpFn fn)
{
    PpmContext ctx;
    if (open_registry(&ctx) != 0)
        return 1;
    fn();
    ppm_context_close(&ctx);
    return 0;
}

static int cmd_show(const char *id)
{
    AudioProfile p;
    if (!id) {
        fprintf(stderr, _("Falta perfil.\n"));
        return 1;
    }
    if (profile_load(id, &p) != 0) {
        fprintf(stderr, _("No pude cargar perfil: %s\n"), id);
        return 1;
    }
    profile_print(&p);
    return 0;
}

static int cmd_reset(void)
{
    if (pipewire_apply_rate_quantum(0, 0) != 0) {
        fprintf(stderr, _("No pude restablecer rate/quantum.\n"));
        return 1;
    }
    state_save_profile("reference");
    puts(_("Rate y quantum vuelven a ser automáticos (perfil reference)."));
    return 0;
}

static int cmd_version(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    if (atlas_json_mode) {
        JsonBuilder *b = json_builder_new();
        json_builder_begin_object(b);
        atlas_json_kv_str(b, "version", ATLAS_VERSION);
        atlas_json_kv_str(b, "data_dir", atlas_data_dir());
        json_builder_end_object(b);
        atlas_json_print(b);
    } else {
        printf(_("audio-profile %s (datos: %s)\n"), ATLAS_VERSION, atlas_data_dir());
    }
    return 0;
}

static int cmd_status(int argc, char **argv)
{
    return atlas_cmd_status(argc > 0 && !strcmp(argv[0], "--probe"));
}

static int cmd_apply(int argc, char **argv)
{
    int by_auto = argc > 1 && !strcmp(argv[1], "--auto");
    if (argc < 1) {
        fprintf(stderr, _("Falta perfil.\n"));
        return 1;
    }
    return atlas_apply_profile_id(argv[0], by_auto) == 0 ? 0 : 1;
}

static int cmd_show_profile(int argc, char **argv)
{
    return cmd_show(argc > 0 ? argv[0] : NULL);
}

static int cmd_alsa_save(int argc, char **argv)
{
    const char *card = "Creative";
    int force = 0, i;
    if (argc < 1) {
        fprintf(stderr, _("Uso: audio-profile alsa-save <nombre> [--card ID] [--force]\n"));
        return 1;
    }
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--card") && i + 1 < argc)
            card = argv[++i];
        else if (!strcmp(argv[i], "--force"))
            force = 1;
    }
    return ppm_alsa_save_preset(argv[0], card, force) == 0 ? 0 : 1;
}

static int cmd_hardware_info(int argc, char **argv)
{
    if (argc < 1) {
        fprintf(stderr, _("Uso: audio-profile hardware-info <id|tarjeta>\n"));
        return 1;
    }
    return atlas_cmd_hardware_info(argv[0]);
}

/* Comandos «<nombre>»: guardar o cargar un estado, o elegir la salida o entrada. */
static int with_name(const char *cmd, int argc, char **argv, int (*fn)(const char *), int needs_registry)
{
    PpmContext ctx;
    int r;
    if (argc < 1) {
        fprintf(stderr, _("Uso: audio-profile %s <nombre>\n"), cmd);
        return 1;
    }
    if (needs_registry && open_registry(&ctx) != 0)
        return 1;
    r = fn(argv[0]);
    if (needs_registry)
        ppm_context_close(&ctx);
    return r == 0 ? 0 : 1;
}

static int cmd_save(int argc, char **argv) { return with_name("save", argc, argv, ppm_profile_save, 0); }
static int cmd_load(int argc, char **argv) { return with_name("load", argc, argv, ppm_profile_load, 0); }

static int cmd_default_sink(int argc, char **argv)
{
    return with_name("default-sink", argc, argv, ppm_set_default_sink, 1);
}

static int cmd_default_source(int argc, char **argv)
{
    return with_name("default-source", argc, argv, ppm_set_default_source, 1);
}

/* Comandos «<objetivo> <valor>» del grafo. */
static int with_target(const char *cmd, int argc, char **argv, int (*fn)(const char *, const char *))
{
    PpmContext ctx;
    int r;
    if (argc < 2) {
        fprintf(stderr, _("Uso: audio-profile %s <objetivo> <valor>\n"), cmd);
        return 1;
    }
    if (open_registry(&ctx) != 0)
        return 1;
    r = fn(argv[0], argv[1]);
    ppm_context_close(&ctx);
    return r == 0 ? 0 : 1;
}

static int move_stream(const char *stream, const char *sink)
{
    ppm_move_prepare(stream, sink);
    return 0;
}

static int cmd_move(int argc, char **argv) { return with_target("move", argc, argv, move_stream); }
static int cmd_volume(int argc, char **argv) { return with_target("volume", argc, argv, ppm_set_volume); }
static int cmd_mute(int argc, char **argv) { return with_target("mute", argc, argv, ppm_set_mute); }

/* Comandos con sus propias opciones: reciben lo que sigue al nombre. */
static const struct {
    const char *name;
    int (*run)(int argc, char **argv);
} commands[] = {
    { "version", cmd_version },
    { "--version", cmd_version },
    /* diagnóstico y recuperación */
    { "status", cmd_status },
    { "recover", atlas_cmd_recover },
    { "card-check", atlas_cmd_card_check },
    { "card-reset", atlas_cmd_card_reset },
    { "test-tone", atlas_cmd_test_tone },
    { "history", atlas_cmd_history },
    { "watch", atlas_cmd_watch },
    /* perfiles */
    { "show", cmd_show_profile },
    { "apply", cmd_apply },
    { "auto", atlas_cmd_auto },
    { "save", cmd_save },
    { "load", cmd_load },
    /* sonido */
    { "dsp", atlas_cmd_dsp },
    { "base", atlas_cmd_base },
    { "output", atlas_cmd_output },
    { "speakers", atlas_cmd_speakers },
    { "upmix", atlas_cmd_upmix },
    { "surround", atlas_cmd_surround },
    { "ee", atlas_cmd_ee },
    { "deps", atlas_cmd_deps },
    { "duck", atlas_cmd_duck },
    { "lang", atlas_cmd_lang },
    { "smartvol", atlas_cmd_smartvol },
    { "night", atlas_cmd_night },
    { "tray", atlas_cmd_tray },
    { "remote", atlas_cmd_remote },
    { "settings", atlas_cmd_settings },
    { "steam-genre", atlas_cmd_steam_genre },
    { "eq", atlas_cmd_eq },
    { "genre-lookup", atlas_cmd_genre_lookup },
    { "alsa-save", cmd_alsa_save },
    /* hardware */
    { "hardware-info", cmd_hardware_info },
    { "hardware-register", atlas_cmd_hardware_register },
    /* grafo (v0.1) */
    { "move", cmd_move },
    { "volume", cmd_volume },
    { "mute", cmd_mute },
    { "default-sink", cmd_default_sink },
    { "default-source", cmd_default_source },
};

/* Comandos sin opciones que devuelven su código de salida. */
static const struct {
    const char *name;
    int (*run)(void);
} simple_commands[] = {
    { "check", atlas_cmd_check },
    { "doctor", atlas_cmd_doctor },
    { "report", atlas_cmd_report },
    { "reset", cmd_reset },
    { "devices", atlas_cmd_devices },
    { "hardware-validate", atlas_cmd_hardware_validate },
};

/* Comandos que solo muestran algo; algunos necesitan el registro de PipeWire. */
static const struct {
    const char *name;
    DumpFn run;
    int needs_registry;
} dump_commands[] = {
    { "list", profile_list, 0 },
    { "profiles", profile_list, 0 },
    { "pw-devices", ppm_device_dump, 1 },
    { "sinks", ppm_node_dump_sinks, 1 },
    { "sources", ppm_node_dump_sources, 1 },
    { "streams", ppm_node_dump_streams, 1 },
    { "ports", ppm_port_dump, 1 },
    { "links", ppm_link_dump, 1 },
    { "graph", ppm_graph_dump, 1 },
    { "wp-info", ppm_wp_core_print_info, 0 },
    { "wp-objects", ppm_wp_dump_objects, 0 },
    { "latency", latency_show, 0 },
    { "monitor", monitor_run, 0 },
};

static int run_command(const char *cmd, int argc, char **argv)
{
    size_t i;

    for (i = 0; i < G_N_ELEMENTS(commands); i++)
        if (!strcmp(cmd, commands[i].name))
            return commands[i].run(argc, argv);
    for (i = 0; i < G_N_ELEMENTS(simple_commands); i++)
        if (!strcmp(cmd, simple_commands[i].name))
            return simple_commands[i].run();
    for (i = 0; i < G_N_ELEMENTS(dump_commands); i++) {
        if (strcmp(cmd, dump_commands[i].name))
            continue;
        if (dump_commands[i].needs_registry)
            return with_registry(dump_commands[i].run);
        dump_commands[i].run();
        return 0;
    }
    if (!strcmp(cmd, "ca0132-optimal"))
        return ppm_alsa_apply_ca0132_optimal() == 0 ? 0 : 1;
    if (!strcmp(cmd, "backup"))
        return backup_create() == 0 ? 0 : 1;

    fprintf(stderr, _("Comando desconocido: %s\n\n"), cmd);
    usage();
    return 2;
}

int main(int argc, char **argv)
{
    char *args[128];
    int n = 0, i;

    /* opciones globales en cualquier posición */
    for (i = 0; i < argc && n < 127; i++) {
        if (i > 0 && !strcmp(argv[i], "--json"))
            atlas_json_mode = 1;
        else if (i > 0 && !strcmp(argv[i], "--quiet"))
            atlas_quiet = 1;
        else
            args[n++] = argv[i];
    }
    args[n] = NULL;

    if (n < 2 || !strcmp(args[1], "help") || !strcmp(args[1], "--help") || !strcmp(args[1], "-h")) {
        usage();
        return 0;
    }
    return run_command(args[1], n - 2, args + 2);
}
