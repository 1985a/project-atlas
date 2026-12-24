#ifndef ATLAS_I18N_H
#define ATLAS_I18N_H

/* Idiomas. El texto del código está en español; _("…") lo devuelve en el
 * idioma elegido (ui.language = es | en | auto, o ATLAS_LANG). Lo que no
 * tenga traducción sale en español: una frase que falte nunca rompe nada.
 * Catálogo: <datos>/i18n/<idioma>.json, {"texto en español": "translation"};
 * lo comparte la ventana (Python). scripts/i18n.py comprueba que esté completo. */

#include <stddef.h>

#define ATLAS_LANG_SOURCE "es"

/* format_arg: gcc sigue comprobando los %s de printf(_("…"), …) */
const char *atlas_tr(const char *text) __attribute__((format_arg(1)));
#define _(s) atlas_tr(s)
/* Marca un texto para el catálogo sin traducirlo aquí (tablas estáticas):
 * se traduce al usarlo, con _(tabla[i]). */
#define N_(s) (s)

/* Idioma en uso: "es" o "en". */
const char *atlas_lang(void);
/* Ruta del catálogo en uso ("" en español). */
const char *atlas_lang_catalog(void);
/* Puro: idioma a usar según lo configurado y el entorno (auto: el del
 * sistema si Atlas lo habla, si no inglés). */
const char *atlas_lang_pick(const char *configured, const char *lc_all, const char *lc_messages, const char *lang);

int atlas_cmd_lang(int argc, char **argv);

#endif
