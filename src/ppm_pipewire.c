#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "atlas.h"
#include "ppm_pipewire.h"

#define PW_TOP_LIMIT_MS 4000

static int parse_pwtop_line(const char *line, PpmAudioNode *n) {
    char state;

    memset(n, 0, sizeof(*n));

    int matched = sscanf(
        line,
        " %c %d %d %d %lfus %lfus %lf %lf %d %63s %d %d %255[^\n]",
        &state,
        &n->id,
        &n->quantum,
        &n->rate,
        &n->wait_us,
        &n->busy_us,
        &n->wq,
        &n->bq,
        &n->err,
        n->format,
        &n->channels,
        &n->format_rate,
        n->name
    );

    return matched >= 10 && state == 'R' && n->quantum > 0 && n->rate > 0;
}

/* Nodo de la tarjeta según pw-top, o 0 si no hay ninguno activo. */
int ppm_get_main_audio_node(PpmAudioNode *node) {
    char *out = NULL, *line, *save = NULL;
    PpmAudioNode n;
    int found = 0;

    /* pw-top no termina solo y no entrega su salida hasta que se le pide acabar:
     * lo hace timeout(1), y por eso el código de salida no dice nada */
    atlas_runl(&out, PW_TOP_LIMIT_MS, "timeout", "1s", "pw-top", "-b", NULL);
    for (line = out ? strtok_r(out, "\n", &save) : NULL; line; line = strtok_r(NULL, "\n", &save)) {
        if (!parse_pwtop_line(line, &n))
            continue;
        if (strstr(line, "alsa_output") || strstr(line, "CA0132") || strstr(line, "analog-surround")) {
            *node = n;
            found = 1;
        }
    }
    free(out);
    return found;
}

double ppm_latency_ms(const PpmAudioNode *node) {
    if (!node || node->rate <= 0)
        return 0.0;

    return ((double)node->quantum / (double)node->rate) * 1000.0;
}

double ppm_budget_us(const PpmAudioNode *node) {
    return ppm_latency_ms(node) * 1000.0;
}

double ppm_dsp_usage_percent(const PpmAudioNode *node) {
    double budget = ppm_budget_us(node);

    if (!node || budget <= 0.0)
        return 0.0;

    return (node->busy_us / budget) * 100.0;
}
