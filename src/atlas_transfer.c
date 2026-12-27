/* Exportar e importar tus ajustes (Atlas y presets de EasyEffects) en un .tar.gz. */
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "atlas.h"
#include "atlas_i18n.h"
#include "atlas_auto.h"
#include "atlas_health.h"
#include "atlas_transfer.h"

#define TRANSFER_TIMEOUT_MS 60000
#define TRANSFER_LIST_MAX (8 << 20)

static const char *home(void)
{
    const char *h = getenv("HOME");
    return h && *h ? h : NULL;
}

/* Ruta relativa a HOME de un directorio, o -1 si no está dentro. */
static int rel_to_home(const char *path, char *out, size_t n)
{
    const char *h = home();
    size_t hl = h ? strlen(h) : 0;

    if (!h || strncmp(path, h, hl) || path[hl] != '/')
        return -1;
    snprintf(out, n, "%s", path + hl + 1);
    return 0;
}

static void ee_output_dir(char *buf, size_t n)
{
    const char *x = getenv("ATLAS_EE_PRESETS_DIR"), *d = getenv("XDG_DATA_HOME");
    if (x && *x)
        snprintf(buf, n, "%s", x);
    else if (d && *d)
        snprintf(buf, n, "%s/easyeffects/output", d);
    else
        snprintf(buf, n, "%s/.local/share/easyeffects/output", home() ? home() : "");
}

int atlas_transfer_member_ok(const char *member, const char *const allowed[])
{
    size_t i;

    if (!member || !*member || member[0] == '/' || strstr(member, "\\"))
        return 0;
    /* ningún componente «..» */
    {
        const char *p = member;
        while (p) {
            if (!strncmp(p, "..", 2) && (p[2] == '/' || p[2] == '\0'))
                return 0;
            p = strchr(p, '/');
            if (p)
                p++;
        }
    }
    if (!strncmp(member, "./", 2))
        member += 2;
    for (i = 0; allowed[i]; i++) {
        size_t l = strlen(allowed[i]);
        if (!strncmp(member, allowed[i], l) && (member[l] == '/' || member[l] == '\0'))
            return 1;
    }
    return 0;
}

int atlas_transfer_type_ok(const char *verbose_line)
{
    /* «tar -tv» empieza cada línea por el tipo: «-» archivo, «d» carpeta,
     * «l»/«h» enlaces, y otras letras para dispositivos y tuberías */
    return verbose_line && (verbose_line[0] == '-' || verbose_line[0] == 'd');
}

/* Comprueba que el archivo solo trae archivos y carpetas normales. Un enlace
 * importado quedaría en tu configuración y otra importación podría escribir
 * a través de él fuera de ella (en ~/.bashrc, por ejemplo). 0 si está bien. */
static int check_types(const char *file)
{
    char *list = NULL, *line, *save = NULL;
    int bad = 0;

    if (atlas_runl(&list, TRANSFER_TIMEOUT_MS, "tar", "--force-local", "--numeric-owner", "-tvzf", file, NULL) != 0 ||
        !list) {
        free(list);
        return -1;
    }
    for (line = strtok_r(list, "\n", &save); line; line = strtok_r(NULL, "\n", &save))
        if (!atlas_transfer_type_ok(line)) {
            fprintf(stderr, _("Contenido no permitido en el archivo: %s\n"), line);
            bad = 1;
        }
    free(list);
    return bad ? -1 : 0;
}

static int export_cmd(const char *file, int with_ee)
{
    char cfg[PATH_MAX], ee[PATH_MAX], eerel[PATH_MAX] = "", abs_file[PATH_MAX];
    const char *argv[16];
    int n = 0, rc;

    if (!home() || rel_to_home(atlas_config_dir(), cfg, sizeof(cfg)) != 0) {
        fprintf(stderr, _("Tu configuración no está dentro de tu carpeta personal: no puedo exportarla.\n"));
        return 1;
    }
    if (file[0] == '/')
        snprintf(abs_file, sizeof(abs_file), "%s", file);
    else {
        char cwd[PATH_MAX];
        if (!getcwd(cwd, sizeof(cwd)))
            return 1;
        snprintf(abs_file, sizeof(abs_file), "%s/%s", cwd, file);
    }
    ee_output_dir(ee, sizeof(ee));
    argv[n++] = "tar";
    argv[n++] = "--force-local";   /* un «:» en el nombre no es otro equipo */
    /* los enlaces viajan como el archivo al que apuntan: al importar no se admiten */
    argv[n++] = "--dereference";
    argv[n++] = "--hard-dereference";
    argv[n++] = "-czf";
    argv[n++] = abs_file;
    argv[n++] = "-C";
    argv[n++] = home();
    argv[n++] = "--exclude=*.bak";
    argv[n++] = "--exclude=remote.key";   /* la clave del móvil no viaja */
    argv[n++] = cfg;
    {
        struct stat st;
        if (with_ee && stat(ee, &st) == 0 && S_ISDIR(st.st_mode) && rel_to_home(ee, eerel, sizeof(eerel)) == 0)
            argv[n++] = eerel;
    }
    argv[n] = NULL;
    if (!atlas_dir_exists(atlas_config_dir())) {
        fprintf(stderr, _("Aún no hay ajustes de Atlas que exportar.\n"));
        return 1;
    }
    rc = atlas_run(argv, NULL, TRANSFER_TIMEOUT_MS, 0);
    if (rc != 0) {
        unlink(abs_file);
        fprintf(stderr, _("No pude crear %s.\n"), abs_file);
        return 1;
    }
    printf(_("Ajustes exportados a %s%s\n"), abs_file, eerel[0] ? _(" (con tus presets de EasyEffects)") : "");
    return 0;
}

static int import_cmd(const char *file)
{
    char cfg[PATH_MAX], ee[PATH_MAX], eerel[PATH_MAX] = "", backup[PATH_MAX], ts[64], *list = NULL;
    const char *allowed[3] = { NULL, NULL, NULL };
    char *line, *save = NULL;
    int bad = 0, count = 0;

    if (!home() || rel_to_home(atlas_config_dir(), cfg, sizeof(cfg)) != 0)
        return 1;
    ee_output_dir(ee, sizeof(ee));
    allowed[0] = cfg;
    if (rel_to_home(ee, eerel, sizeof(eerel)) == 0)
        allowed[1] = eerel;
    /* primero mirar qué trae: solo esas dos carpetas, nada fuera de ellas */
    if (atlas_runl(&list, TRANSFER_TIMEOUT_MS, "tar", "--force-local", "-tzf", file, NULL) != 0 || !list) {
        fprintf(stderr, _("%s no es un archivo de ajustes válido.\n"), file);
        free(list);
        return 1;
    }
    for (line = strtok_r(list, "\n", &save); line; line = strtok_r(NULL, "\n", &save), count++)
        if (!atlas_transfer_member_ok(line, allowed)) {
            fprintf(stderr, _("Contenido no permitido en el archivo: %s\n"), line);
            bad = 1;
        }
    free(list);
    if (bad || !count || check_types(file) != 0)
        return 1;
    /* lo de ahora queda guardado por si acaso (si hay algo) */
    backup[0] = '\0';
    atlas_timestamp(ts, sizeof(ts), 1);
    for (char *p = ts; *p; p++)
        if (*p == ':' || *p == ' ')
            *p = '-';
    atlas_mkdirs(atlas_state_dir());
    snprintf(backup, sizeof(backup), "%s/ajustes-antes-de-importar-%s.tar.gz", atlas_state_dir(), ts);
    if (atlas_dir_exists(atlas_config_dir())) {
        if (export_cmd(backup, 1) != 0)
            return 1;
    } else {
        backup[0] = '\0';
    }
    /* sin dueños ni permisos del archivo: todo queda tuyo. La clave del móvil
     * nunca se importa: quien hizo el archivo la conocería */
    if (atlas_runl(NULL, TRANSFER_TIMEOUT_MS, "tar", "--force-local", "--exclude=remote.key", "-xzf", file, "-C", home(), "--no-same-owner",
                   "--no-same-permissions", "--no-overwrite-dir", "--no-unquote", NULL) != 0) {
        fprintf(stderr, _("No pude importar %s.\n"), file);
        return 1;
    }
    if (backup[0])
        printf(_("Ajustes importados. Los de antes están en %s\n"), backup);
    else
        puts(_("Ajustes importados."));
    {
        char cur[128];
        atlas_current_profile(cur, sizeof(cur));
        if (strcmp(cur, "ninguno"))
            atlas_apply_profile_id(cur, 1);
    }
    return 0;
}

int atlas_cmd_settings(int argc, char **argv)
{
    const char *sub = argc > 0 ? argv[0] : "";

    if (!strcmp(sub, "export") && argc > 1) {
        int with_ee = !(argc > 2 && !strcmp(argv[2], "--no-easyeffects"));
        return export_cmd(argv[1], with_ee);
    }
    if (!strcmp(sub, "import") && argc > 1)
        return import_cmd(argv[1]);
    fprintf(stderr, _("Uso: audio-profile settings export <archivo.tar.gz> [--no-easyeffects]\n"
                    "     audio-profile settings import <archivo.tar.gz>\n"));
    return 2;
}
