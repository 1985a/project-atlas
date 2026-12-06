#ifndef ATLAS_MPD_H
#define ATLAS_MPD_H

/*
 * Cliente mínimo del protocolo de MPD (texto por socket), para saber qué
 * canción suena y de qué género es la biblioteca de un artista o carpeta.
 *
 * Dos usos:
 *  - consultas cortas (atlas_mpd_command), con tiempo límite: MPD es local y
 *    responde en milisegundos, pero el daemon nunca debe quedarse colgado;
 *  - una conexión en espera (`idle player database`) que el daemon vigila
 *    con su bucle de eventos: MPD avisa al cambiar de canción, sin sondeos.
 *
 * Dónde está MPD (atlas_mpd_default_addr): eq.mpd de atlas.conf, o
 * $MPD_HOST/$MPD_PORT, o $XDG_RUNTIME_DIR/mpd/socket, o 127.0.0.1:6600.
 */

#include <stddef.h>

#define ATLAS_MPD_PLAYER   0x1
#define ATLAS_MPD_DATABASE 0x2
#define ATLAS_MPD_IDLE_DONE 0x100   /* respuesta a idle completa (con o sin cambios) */

typedef struct {
    int is_unix;
    char host[256];   /* ruta del socket o nombre/IP */
    char port[8];
} AtlasMpdAddr;

typedef struct {
    int fd;           /* -1 = cerrado */
    char *buf;        /* respuesta en curso (modo idle) */
    size_t len;
    size_t cap;
} AtlasMpd;

/* ---------------------------------------------------------- puras */

/* "valor" con \ y " escapados. -1 si no cabe o trae saltos de línea. */
int atlas_mpd_quote(const char *in, char *out, size_t n);
/* Argumento de filtro ya listo para el protocolo:
 * op != NULL → "(Tag op \"valor\")";  op == NULL → "(Tag \"valor\")" (base). */
int atlas_mpd_filter_arg(const char *tag, const char *op, const char *value, char *out, size_t n);
/* Valor de "Clave: valor" en una respuesta; si se repite, unidos con ";".
 * 0 si estaba, -1 si no (out queda vacío). */
int atlas_mpd_field(const char *reply, const char *key, char *out, size_t n);
/* 1 = respuesta completa (OK), -1 = error (ACK), 0 = falta leer. */
int atlas_mpd_reply_end(const char *reply);
/* Máscara ATLAS_MPD_* de una respuesta a idle. */
int atlas_mpd_idle_changes(const char *reply);
/* "ruta", "host", "host:puerto" o "clave@host"; port_env = $MPD_PORT. */
int atlas_mpd_parse_addr(const char *where, const char *port_env, AtlasMpdAddr *a);

/* ------------------------------------------------------- conexión */

/* Dirección por defecto (ver arriba). */
void atlas_mpd_default_addr(char *out, size_t n);
/* where NULL o "" = por defecto. 0 si conectó y MPD saludó. */
int atlas_mpd_connect(AtlasMpd *c, const char *where, int timeout_ms);
void atlas_mpd_close(AtlasMpd *c);
/* Envía cmd y devuelve la respuesta completa en *reply (free). 0 = OK,
 * -1 = ACK, error de conexión o tiempo agotado. */
int atlas_mpd_command(AtlasMpd *c, const char *cmd, char **reply, int timeout_ms);

/* Modo espera: enviar "idle player database" y, cuando el fd tenga datos,
 * leer sin bloquear. idle_read devuelve, cuando la respuesta llegó entera,
 * ATLAS_MPD_IDLE_DONE | máscara de cambios (hay que volver a llamar a
 * idle_start); 0 si aún falta; -1 si la conexión se cerró. */
int atlas_mpd_idle_start(AtlasMpd *c);
int atlas_mpd_idle_read(AtlasMpd *c);

#endif
