#ifndef ATLAS_OUTPUT_H
#define ATLAS_OUTPUT_H

/*
 * Modo de salida: altavoces (5.1) o auriculares.
 *
 * Auriculares =
 *   - perfil de tarjeta estéreo en PipeWire (mezcla correcta del 5.1),
 *   - capa DSP "headphones" (Output Select=Headphone) tras la base de volumen,
 *   - variante "<perfil>.hp" de cada preset (surround virtual, menos X-Bass).
 * La base de volumen del usuario se mantiene en ambos modos.
 *
 * Una tarjeta sin auriculares en la Hardware DB (la integrada de un portátil)
 * se maneja con los puertos que da PipeWire (Speaker / Headphones): al
 * enchufar, WirePlumber ya pasa el sonido a los auriculares y Atlas pregunta
 * si se queda ahí o sigue por los altavoces.
 *
 * El jack de la Sound Blaster Z puede marcar "on" siempre, así que el modo
 * automático reacciona a CAMBIOS del jack, no a su valor.
 */

#include "atlas_audio.h"

typedef enum { ATLAS_OUT_SPEAKERS = 0, ATLAS_OUT_HEADPHONES = 1 } AtlasOutputMode;

AtlasOutputMode atlas_output_mode(void);
const char *atlas_output_mode_name(AtlasOutputMode m);

/* Cambia el modo y reaplica el perfil actual. 0 si OK. */
int atlas_output_set(AtlasOutputMode m, const char *reason);


/* Altavoces y auriculares de una misma tarjeta, según sus puertos. */
typedef struct {
    int card;
    char card_name[ATLAS_NAME];
    char sink[ATLAS_NAME];
    char hp_port[128], spk_port[128];
    int plugged;                    /* 1 enchufados · 0 no · -1 no se sabe */
    AtlasOutputMode active;         /* por dónde suena ahora */
} AtlasPortOutput;

/* 1 si la salida en uso es de una tarjeta con altavoces y auriculares. */
int atlas_output_ports_find(const AtlasAudio *a, AtlasPortOutput *o);
/* Tarjeta ALSA que se maneja por puertos, o -1. Se recuerda un minuto. */
int atlas_output_ports_card(void);
/* ¿Es un control que PipeWire mueve al cambiar de puerto en esa tarjeta?
 * («Headphone Playback Switch», «Auto-Mute Mode»...) La base no debe tocarlo. */
int atlas_output_port_control(int card, const char *name);

/* Tick del daemon: sigue los cambios del jack si output.follow_jack=yes.
 * self_exe: esta CLI; la ventana de la pregunta está a su lado. */
void atlas_output_tick(const char *self_exe);

int atlas_cmd_output(int argc, char **argv);

#endif
