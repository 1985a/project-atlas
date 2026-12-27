#ifndef ATLAS_TRANSFER_H
#define ATLAS_TRANSFER_H

/*
 * Llevar tus ajustes a otro PC o a una instalación nueva:
 *   audio-profile settings export <archivo.tar.gz> [--no-easyeffects]
 *   audio-profile settings import <archivo.tar.gz>
 * El archivo lleva ~/.config/audio-profile y los presets de salida de
 * EasyEffects; al importar solo se aceptan esas dos carpetas.
 */

/* ¿Puede entrar este miembro del tar? (relativo, sin «..», dentro de allowed). */
int atlas_transfer_member_ok(const char *member, const char *const allowed[]);

/* ¿Es un archivo o carpeta normal? Recibe una línea de «tar -tv». Los enlaces
 * se rechazan: permitirían escribir fuera de las dos carpetas. */
int atlas_transfer_type_ok(const char *verbose_line);

int atlas_cmd_settings(int argc, char **argv);

#endif
