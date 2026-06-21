#include "util.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

/* ------------------------------------------------------------------ */

void die(const char *fmt, ...)
{
    va_list ap;
    fflush(stdout);
    fputs("spotextractor: ", stderr);
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
    exit(1);
}

void warnx_(const char *fmt, ...)
{
    va_list ap;
    fflush(stdout);
    fputs("spotextractor: ", stderr);
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
}

void *xmalloc(size_t n)
{
    void *p = malloc(n ? n : 1);
    if (!p) die("out of memory");
    return p;
}

void *xcalloc(size_t n, size_t sz)
{
    void *p = calloc(n ? n : 1, sz ? sz : 1);
    if (!p) die("out of memory");
    return p;
}

void *xrealloc(void *p, size_t n)
{
    void *q = realloc(p, n ? n : 1);
    if (!q) die("out of memory");
    return q;
}

char *xstrdup(const char *s)
{
    size_t n = strlen(s) + 1;
    char *p = xmalloc(n);
    memcpy(p, s, n);
    return p;
}

char *xstrndup(const char *s, size_t n)
{
    char *p = xmalloc(n + 1);
    memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

/* ------------------------------------------------------------------ *
 * strbuf
 * ------------------------------------------------------------------ */

void sb_init(strbuf *sb)
{
    sb->cap = 64;
    sb->len = 0;
    sb->data = xmalloc(sb->cap);
    sb->data[0] = '\0';
}

void sb_free(strbuf *sb)
{
    free(sb->data);
    sb->data = NULL;
    sb->len = sb->cap = 0;
}

void sb_reset(strbuf *sb)
{
    sb->len = 0;
    if (sb->data) sb->data[0] = '\0';
}

void sb_ensure(strbuf *sb, size_t extra)
{
    size_t need = sb->len + extra + 1; /* +1 for NUL */
    if (need <= sb->cap) return;
    while (sb->cap < need) sb->cap *= 2;
    sb->data = xrealloc(sb->data, sb->cap);
}

void sb_putc(strbuf *sb, char c)
{
    sb_ensure(sb, 1);
    sb->data[sb->len++] = c;
    sb->data[sb->len] = '\0';
}

void sb_append_len(strbuf *sb, const char *s, size_t n)
{
    sb_ensure(sb, n);
    memcpy(sb->data + sb->len, s, n);
    sb->len += n;
    sb->data[sb->len] = '\0';
}

void sb_append(strbuf *sb, const char *s)
{
    sb_append_len(sb, s, strlen(s));
}

void sb_appendf(strbuf *sb, const char *fmt, ...)
{
    va_list ap, ap2;
    va_start(ap, fmt);
    va_copy(ap2, ap);
    int n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (n < 0) { va_end(ap2); die("vsnprintf failed"); }
    sb_ensure(sb, (size_t)n);
    vsnprintf(sb->data + sb->len, (size_t)n + 1, fmt, ap2);
    va_end(ap2);
    sb->len += (size_t)n;
}

char *sb_detach(strbuf *sb)
{
    char *d = sb->data;
    sb->data = NULL;
    sb->len = sb->cap = 0;
    return d;
}

void sb_append_json_string(strbuf *sb, const char *s)
{
    if (!s) s = "";
    sb_putc(sb, '"');
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        switch (*p) {
            case '"':  sb_append(sb, "\\\""); break;
            case '\\': sb_append(sb, "\\\\"); break;
            case '\n': sb_append(sb, "\\n");  break;
            case '\r': sb_append(sb, "\\r");  break;
            case '\t': sb_append(sb, "\\t");  break;
            default:
                if (*p < 0x20) sb_appendf(sb, "\\u%04x", *p);
                else sb_putc(sb, (char)*p);
        }
    }
    sb_putc(sb, '"');
}

/* ------------------------------------------------------------------ *
 * File helpers
 * ------------------------------------------------------------------ */

char *read_file(const char *path, size_t *out_len)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    strbuf sb; sb_init(&sb);
    char tmp[8192];
    size_t r;
    while ((r = fread(tmp, 1, sizeof tmp, f)) > 0)
        sb_append_len(&sb, tmp, r);
    if (ferror(f)) { fclose(f); sb_free(&sb); return NULL; }
    fclose(f);
    if (out_len) *out_len = sb.len;
    return sb_detach(&sb);
}

int write_file_mode(const char *path, const void *buf, size_t len, int mode)
{
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, mode);
    if (fd < 0) return -1;
    /* Ensure mode even if the file pre-existed with looser perms. */
    if (fchmod(fd, (mode_t)mode) != 0) { close(fd); return -1; }
    const char *p = buf;
    size_t left = len;
    while (left > 0) {
        ssize_t w = write(fd, p, left);
        if (w < 0) {
            if (errno == EINTR) continue;
            close(fd);
            return -1;
        }
        p += w;
        left -= (size_t)w;
    }
    if (close(fd) != 0) return -1;
    return 0;
}

int mkdir_p(const char *path, int mode)
{
    char *tmp = xstrdup(path);
    size_t len = strlen(tmp);
    if (len == 0) { free(tmp); return -1; }
    for (size_t i = 1; i < len; i++) {
        if (tmp[i] == '/') {
            tmp[i] = '\0';
            if (mkdir(tmp, (mode_t)mode) != 0 && errno != EEXIST) {
                free(tmp); return -1;
            }
            tmp[i] = '/';
        }
    }
    if (mkdir(tmp, (mode_t)mode) != 0 && errno != EEXIST) {
        free(tmp); return -1;
    }
    free(tmp);
    return 0;
}

char *path_join(const char *dir, const char *name)
{
    size_t dn = strlen(dir), nn = strlen(name);
    int slash = (dn > 0 && dir[dn - 1] == '/') ? 0 : 1;
    char *p = xmalloc(dn + (size_t)slash + nn + 1);
    memcpy(p, dir, dn);
    if (slash) p[dn] = '/';
    memcpy(p + dn + slash, name, nn);
    p[dn + (size_t)slash + nn] = '\0';
    return p;
}

char *config_dir(void)
{
    const char *xdg = getenv("XDG_CONFIG_HOME");
    char *base;
    if (xdg && xdg[0]) {
        base = path_join(xdg, "spotextractor");
    } else {
        const char *home = getenv("HOME");
        if (!home || !home[0]) die("HOME not set; cannot locate config dir");
        char *cfg = path_join(home, ".config");
        base = path_join(cfg, "spotextractor");
        free(cfg);
    }
    if (mkdir_p(base, 0700) != 0)
        die("cannot create config dir %s: %s", base, strerror(errno));
    return base;
}

/* ------------------------------------------------------------------ *
 * Misc
 * ------------------------------------------------------------------ */

char *url_encode(const char *s)
{
    static const char *hex = "0123456789ABCDEF";
    strbuf sb; sb_init(&sb);
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        unsigned char c = *p;
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' ||
            c == '.' || c == '~') {
            sb_putc(&sb, (char)c);
        } else {
            sb_putc(&sb, '%');
            sb_putc(&sb, hex[c >> 4]);
            sb_putc(&sb, hex[c & 0xF]);
        }
    }
    return sb_detach(&sb);
}

int random_bytes(uint8_t *buf, size_t n)
{
    FILE *f = fopen("/dev/urandom", "rb");
    if (!f) return -1;
    size_t got = fread(buf, 1, n, f);
    fclose(f);
    return got == n ? 0 : -1;
}

static int hexval(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

char *url_decode(const char *s, size_t len)
{
    strbuf sb; sb_init(&sb);
    for (size_t i = 0; i < len; i++) {
        char c = s[i];
        if (c == '%' && i + 2 < len) {
            int hi = hexval((unsigned char)s[i+1]);
            int lo = hexval((unsigned char)s[i+2]);
            if (hi >= 0 && lo >= 0) {
                sb_putc(&sb, (char)((hi << 4) | lo));
                i += 2;
                continue;
            }
        }
        if (c == '+') sb_putc(&sb, ' ');
        else sb_putc(&sb, c);
    }
    return sb_detach(&sb);
}
