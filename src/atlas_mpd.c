#define _GNU_SOURCE
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <netdb.h>
#include <poll.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include "atlas.h"
#include "atlas_mpd.h"

#define MPD_DEFAULT_PORT   "6600"
#define MPD_REPLY_MAX      (1024 * 1024)   /* una respuesta mayor es un error */
#define MPD_READ_CHUNK     4096

/* ============================================================== puras */

int atlas_mpd_quote(const char *in, char *out, size_t n)
{
    size_t o = 0;

    if (!in || n < 3)
        return -1;
    out[o++] = '"';
    for (; *in; in++) {
        if (*in == '\n' || *in == '\r')
            return -1;
        if (*in == '"' || *in == '\\') {
            if (o + 1 >= n)
                return -1;
            out[o++] = '\\';
        }
        if (o + 1 >= n)
            return -1;
        out[o++] = *in;
    }
    if (o + 2 > n)
        return -1;
    out[o++] = '"';
    out[o] = '\0';
    return 0;
}

int atlas_mpd_filter_arg(const char *tag, const char *op, const char *value, char *out, size_t n)
{
    char quoted[1024], expr[1200];
    int w;

    if (!tag || !value || atlas_mpd_quote(value, quoted, sizeof(quoted)) != 0)
        return -1;
    if (op)
        w = snprintf(expr, sizeof(expr), "(%s %s %s)", tag, op, quoted);
    else
        w = snprintf(expr, sizeof(expr), "(%s %s)", tag, quoted);
    if (w < 0 || (size_t)w >= sizeof(expr))
        return -1;
    /* la expresión entera es un argumento: se vuelve a escapar */
    return atlas_mpd_quote(expr, out, n);
}

int atlas_mpd_field(const char *reply, const char *key, char *out, size_t n)
{
    size_t klen, o = 0;
    const char *p = reply;
    int found = 0;

    if (n)
        out[0] = '\0';
    if (!reply || !key || !n)
        return -1;
    klen = strlen(key);
    while (*p) {
        const char *eol = strchr(p, '\n');
        size_t len = eol ? (size_t)(eol - p) : strlen(p);
        if (len > klen + 1 && !strncmp(p, key, klen) && p[klen] == ':' && p[klen + 1] == ' ') {
            const char *v = p + klen + 2;
            size_t vlen = len - klen - 2;
            if (found && o + 1 < n)
                out[o++] = ';';
            if (vlen > n - 1 - o)
                vlen = n - 1 - o;
            memcpy(out + o, v, vlen);
            o += vlen;
            out[o] = '\0';
            found = 1;
        }
        p += len + (eol ? 1 : 0);
    }
    atlas_clean_text(out);   /* las etiquetas pueden venir de una radio de internet */
    return found ? 0 : -1;
}

int atlas_mpd_reply_end(const char *reply)
{
    const char *line = reply;

    if (!reply)
        return 0;
    /* la respuesta termina en una línea completa "OK" o "ACK ..." */
    while (*line) {
        const char *eol = strchr(line, '\n');
        if (!eol)
            return 0;
        if (eol - line == 2 && !strncmp(line, "OK", 2))
            return 1;
        if (!strncmp(line, "ACK ", 4))
            return -1;
        line = eol + 1;
    }
    return 0;
}

int atlas_mpd_idle_changes(const char *reply)
{
    int mask = 0;
    if (!reply)
        return 0;
    if (strstr(reply, "changed: player\n"))
        mask |= ATLAS_MPD_PLAYER;
    if (strstr(reply, "changed: database\n"))
        mask |= ATLAS_MPD_DATABASE;
    return mask;
}

static int port_ok(const char *p)
{
    size_t i;
    if (!p || !*p || strlen(p) > 5)
        return 0;
    for (i = 0; p[i]; i++)
        if (!isdigit((unsigned char)p[i]))
            return 0;
    return atoi(p) > 0 && atoi(p) < 65536;
}

int atlas_mpd_parse_addr(const char *where, const char *port_env, AtlasMpdAddr *a)
{
    const char *at, *colon;

    memset(a, 0, sizeof(*a));
    if (!where || !*where)
        return -1;
    /* «clave@host»: la contraseña no la usamos (solo consultamos) */
    at = strrchr(where, '@');
    if (at && at != where)
        where = at + 1;
    if (where[0] == '/' || where[0] == '@') {
        a->is_unix = 1;
        snprintf(a->host, sizeof(a->host), "%s", where);
        return 0;
    }
    colon = strrchr(where, ':');
    if (colon) {
        snprintf(a->host, sizeof(a->host), "%.*s", (int)(colon - where), where);
        snprintf(a->port, sizeof(a->port), "%s", colon + 1);
    } else {
        snprintf(a->host, sizeof(a->host), "%s", where);
        snprintf(a->port, sizeof(a->port), "%s", port_env && *port_env ? port_env : MPD_DEFAULT_PORT);
    }
    return a->host[0] && port_ok(a->port) ? 0 : -1;
}

/* =========================================================== conexión */

void atlas_mpd_default_addr(char *out, size_t n)
{
    const char *conf = atlas_conf_get("eq.mpd");
    const char *host = getenv("MPD_HOST");
    const char *run = getenv("XDG_RUNTIME_DIR");
    char sock[PATH_MAX];

    if (conf && *conf) {
        snprintf(out, n, "%s", conf);
        return;
    }
    if (host && *host) {
        const char *port = getenv("MPD_PORT");
        if (port && *port && !strchr(host, '/') && !strrchr(host, ':'))
            snprintf(out, n, "%s:%s", host, port);
        else
            snprintf(out, n, "%s", host);
        return;
    }
    if (run && *run) {
        snprintf(sock, sizeof(sock), "%s/mpd/socket", run);
        if (access(sock, F_OK) == 0) {
            snprintf(out, n, "%s", sock);
            return;
        }
    }
    snprintf(out, n, "127.0.0.1:" MPD_DEFAULT_PORT);
}

void atlas_mpd_close(AtlasMpd *c)
{
    if (!c)
        return;
    if (c->fd >= 0)
        close(c->fd);
    c->fd = -1;
    free(c->buf);
    c->buf = NULL;
    c->len = c->cap = 0;
}

/* Espera a que el fd esté listo, contando contra un plazo absoluto. */
static int wait_fd(int fd, short events, long long deadline)
{
    for (;;) {
        struct pollfd p = { .fd = fd, .events = events };
        long long left = deadline - atlas_now_ms();
        int r;
        if (left <= 0)
            return 0;
        r = poll(&p, 1, (int)left);
        if (r < 0 && errno == EINTR)
            continue;
        return r > 0 && !(p.revents & (POLLERR | POLLNVAL)) ? 1 : 0;
    }
}

static int connect_fd(const AtlasMpdAddr *a, long long deadline)
{
    struct addrinfo hints = {0}, *res = NULL, *ai;
    int fd = -1;

    if (a->is_unix) {
        struct sockaddr_un sa = { .sun_family = AF_UNIX };
        socklen_t len;
        if (strlen(a->host) >= sizeof(sa.sun_path))
            return -1;
        snprintf(sa.sun_path, sizeof(sa.sun_path), "%s", a->host);
        len = (socklen_t)(offsetof(struct sockaddr_un, sun_path) + strlen(a->host));
        if (a->host[0] == '@')
            sa.sun_path[0] = '\0';   /* socket abstracto */
        else
            len++;
        fd = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
        if (fd < 0)
            return -1;
        if (connect(fd, (struct sockaddr *)&sa, len) == 0 ||
            (errno == EINPROGRESS && wait_fd(fd, POLLOUT, deadline)))
            return fd;
        close(fd);
        return -1;
    }
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_NUMERICSERV;
    if (getaddrinfo(a->host, a->port, &hints, &res) != 0)
        return -1;
    for (ai = res; ai; ai = ai->ai_next) {
        int err = 0;
        socklen_t el = sizeof(err);
        fd = socket(ai->ai_family, ai->ai_socktype | SOCK_NONBLOCK | SOCK_CLOEXEC, ai->ai_protocol);
        if (fd < 0)
            continue;
        if (connect(fd, ai->ai_addr, ai->ai_addrlen) == 0)
            break;
        if (errno == EINPROGRESS && wait_fd(fd, POLLOUT, deadline) &&
            getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &el) == 0 && err == 0)
            break;
        close(fd);
        fd = -1;
    }
    freeaddrinfo(res);
    return fd;
}

static int write_all(int fd, const char *s, size_t len, long long deadline)
{
    while (len) {
        ssize_t w = send(fd, s, len, MSG_NOSIGNAL);
        if (w > 0) {
            s += w;
            len -= (size_t)w;
        } else if (w < 0 && (errno == EAGAIN || errno == EINTR)) {
            if (!wait_fd(fd, POLLOUT, deadline))
                return -1;
        } else {
            return -1;
        }
    }
    return 0;
}

/* Lee lo que haya en el fd y lo añade al búfer. 1 = leyó, 0 = nada por
 * ahora, -1 = cerrado o error. */
static int read_more(AtlasMpd *c)
{
    for (;;) {
        ssize_t r;
        if (c->cap - c->len < MPD_READ_CHUNK + 1) {
            size_t cap = c->cap ? c->cap * 2 : MPD_READ_CHUNK * 2;
            char *b;
            if (cap > MPD_REPLY_MAX)
                return -1;
            b = realloc(c->buf, cap);
            if (!b)
                return -1;
            c->buf = b;
            c->cap = cap;
            /* memoria nueva: sin terminar, un '\n' de restos se tomaría
             * por una respuesta (si recv da EAGAIN) */
            c->buf[c->len] = '\0';
        }
        r = recv(c->fd, c->buf + c->len, c->cap - c->len - 1, 0);
        if (r > 0) {
            c->len += (size_t)r;
            c->buf[c->len] = '\0';
            return 1;
        }
        if (r < 0 && errno == EINTR)
            continue;
        if (r < 0 && errno == EAGAIN)
            return 0;
        return -1;
    }
}

/* Lee hasta tener una respuesta completa. 1 OK, -1 ACK o fallo. */
static int read_reply(AtlasMpd *c, long long deadline)
{
    for (;;) {
        int end, r;
        if (c->buf) {
            end = atlas_mpd_reply_end(c->buf);
            if (end)
                return end;
        }
        r = read_more(c);
        if (r < 0)
            return -1;
        if (r == 0 && !wait_fd(c->fd, POLLIN, deadline))
            return -1;
    }
}

int atlas_mpd_connect(AtlasMpd *c, const char *where, int timeout_ms)
{
    char def[PATH_MAX];
    AtlasMpdAddr a;
    long long deadline = atlas_now_ms() + timeout_ms;

    memset(c, 0, sizeof(*c));
    c->fd = -1;
    if (!where || !*where) {
        atlas_mpd_default_addr(def, sizeof(def));
        where = def;
    }
    if (atlas_mpd_parse_addr(where, getenv("MPD_PORT"), &a) != 0)
        return -1;
    c->fd = connect_fd(&a, deadline);
    if (c->fd < 0)
        return -1;
    /* saludo: "OK MPD 0.25.0" */
    for (;;) {
        int r;
        if (c->buf && strchr(c->buf, '\n'))
            break;
        r = read_more(c);
        if (r < 0 || (r == 0 && !wait_fd(c->fd, POLLIN, deadline))) {
            atlas_mpd_close(c);
            return -1;
        }
    }
    if (strncmp(c->buf, "OK MPD ", 7) != 0) {
        atlas_mpd_close(c);
        return -1;
    }
    c->len = 0;
    c->buf[0] = '\0';
    return 0;
}

int atlas_mpd_command(AtlasMpd *c, const char *cmd, char **reply, int timeout_ms)
{
    long long deadline = atlas_now_ms() + timeout_ms;
    char line[4096];
    int w, r;

    if (reply)
        *reply = NULL;
    if (!c || c->fd < 0 || !cmd || strpbrk(cmd, "\r\n"))
        return -1;
    w = snprintf(line, sizeof(line), "%s\n", cmd);
    if (w < 0 || (size_t)w >= sizeof(line))
        return -1;
    c->len = 0;
    if (c->buf)
        c->buf[0] = '\0';
    if (write_all(c->fd, line, (size_t)w, deadline) != 0)
        return -1;
    r = read_reply(c, deadline);
    if (r != 1)
        return -1;
    if (reply) {
        *reply = strdup(c->buf);
        if (!*reply)
            return -1;
    }
    c->len = 0;
    c->buf[0] = '\0';
    return 0;
}

int atlas_mpd_idle_start(AtlasMpd *c)
{
    static const char cmd[] = "idle player database\n";
    if (!c || c->fd < 0)
        return -1;
    c->len = 0;
    if (c->buf)
        c->buf[0] = '\0';
    return write_all(c->fd, cmd, sizeof(cmd) - 1, atlas_now_ms() + 500);
}

int atlas_mpd_idle_read(AtlasMpd *c)
{
    int r, end, mask;

    if (!c || c->fd < 0)
        return -1;
    while ((r = read_more(c)) > 0)
        ;
    if (r < 0)
        return -1;
    if (!c->buf)
        return 0;
    end = atlas_mpd_reply_end(c->buf);
    if (end == 0)
        return 0;
    if (end < 0)
        return -1;
    mask = atlas_mpd_idle_changes(c->buf);
    c->len = 0;
    c->buf[0] = '\0';
    return ATLAS_MPD_IDLE_DONE | mask;
}
