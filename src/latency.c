#include "latency.h"
#include <stdio.h>
#include "ppm_pipewire.h"
#include "atlas_i18n.h"

void latency_show(void) {
    PpmAudioNode n;

    puts(_("PPM Latency Report"));
    puts("==================");
    puts("");

    if (!ppm_get_main_audio_node(&n)) {
        puts(_("No pude detectar el nodo principal de audio."));
        return;
    }

    double latency = ppm_latency_ms(&n);
    double budget = ppm_budget_us(&n);
    double usage = ppm_dsp_usage_percent(&n);

    puts(_("Nodo principal"));
    puts("--------------");
    printf(_("ID: %d\n"), n.id);
    printf(_("Nombre: %s\n"), n.name);
    printf(_("Formato: %s / %d canales / %d Hz\n"), n.format, n.channels, n.format_rate);
    puts("");

    puts(_("Reloj"));
    puts("-----");
    printf(_("Rate: %d Hz\n"), n.rate);
    printf(_("Quantum: %d samples\n"), n.quantum);
    printf(_("Latencia estimada: %.2f ms\n"), latency);
    puts("");

    puts(_("DSP / Budget"));
    puts("------------");
    printf(_("Busy: %.2f us\n"), n.busy_us);
    printf(_("Budget: %.2f us\n"), budget);
    printf(_("Uso DSP estimado: %.2f %%\n"), usage);
    puts("");

    puts(_("Estado"));
    puts("------");
    if (usage < 30.0)
        puts(_("✓ Excelente"));
    else if (usage < 60.0)
        puts(_("✓ Bueno"));
    else if (usage < 85.0)
        puts(_("⚠ Carga alta"));
    else
        puts(_("⚠ Riesgo de cortes"));
}
