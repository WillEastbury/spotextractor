#ifndef SPOTEXTRACTOR_UTIL_H
#define SPOTEXTRACTOR_UTIL_H

#include <stddef.h>
#include <stdarg.h>
#include <stdint.h>

/* ------------------------------------------------------------------ *
 * Fatal error / memory helpers
 * ------------------------------------------------------------------ */

/* Print "spotextractor: " + formatted message to stderr and exit(1). */
void die(const char *fmt, ...);

/* Print a formatted warning to stderr (no exit). */
void warnx_(const char *fmt, ...);

void *xmalloc(size_t n);
void *xcalloc(size_t n, size_t sz);
void *xrealloc(void *p, size_t n);
char *xstrdup(const char *s);
char *xstrndup(const char *s, size_t n);

/* ------------------------------------------------------------------ *
 * strbuf — a growable byte buffer (always NUL-terminated).
 * ------------------------------------------------------------------ */
typedef struct {
    char  *data;   /* NUL-terminated */
    size_t len;    /* bytes used, excluding the NUL */
    size_t cap;    /* allocated capacity */
} strbuf;

void  sb_init(strbuf *sb);
void  sb_free(strbuf *sb);
void  sb_reset(strbuf *sb);                       /* len=0, keep capacity */
void  sb_ensure(strbuf *sb, size_t extra);        /* room for `extra` more */
void  sb_putc(strbuf *sb, char c);
void  sb_append(strbuf *sb, const char *s);
void  sb_append_len(strbuf *sb, const char *s, size_t n);
void  sb_appendf(strbuf *sb, const char *fmt, ...);
/* Detach the buffer: returns malloc'd string, resets sb to empty. */
char *sb_detach(strbuf *sb);

/* Append `s` as a quoted, escaped JSON string (including the quotes). */
void sb_append_json_string(strbuf *sb, const char *s);

/* ------------------------------------------------------------------ *
 * File helpers
 * ------------------------------------------------------------------ */

/* Read an entire file into a malloc'd, NUL-terminated buffer.
 * Returns NULL on error. *out_len (if non-NULL) gets byte length. */
char *read_file(const char *path, size_t *out_len);

/* Write `len` bytes to `path` with the given mode (e.g. 0600).
 * Creates/truncates. Returns 0 on success, -1 on error. */
int write_file_mode(const char *path, const void *buf, size_t len, int mode);

/* mkdir -p with the given mode for created components. 0 on success. */
int mkdir_p(const char *path, int mode);

/* Return malloc'd "$HOME/.config/spotextractor", creating it (0700) if
 * needed. Caller frees. die()s on failure. */
char *config_dir(void);

/* Join dir + "/" + name into a malloc'd path. */
char *path_join(const char *dir, const char *name);

/* ------------------------------------------------------------------ *
 * Misc string helpers
 * ------------------------------------------------------------------ */

/* URL-encode (RFC 3986 unreserved kept) into a malloc'd string. */
char *url_encode(const char *s);

/* URL-decode (%XX and '+' -> space) into a malloc'd string. */
char *url_decode(const char *s, size_t len);

/* Fill `buf` with `n` cryptographically-random bytes from the OS.
 * Returns 0 on success, -1 on failure. */
int random_bytes(uint8_t *buf, size_t n);

#endif /* SPOTEXTRACTOR_UTIL_H */
