#ifndef SPOTEXTRACTOR_CSV_H
#define SPOTEXTRACTOR_CSV_H

#include <stddef.h>
#include "util.h"

/* A parsed CSV table (RFC 4180-ish: comma sep, double-quote quoting,
 * "" escapes a quote, fields may contain newlines when quoted). */
typedef struct {
    char  **fields;
    size_t  n;
} csv_row;

typedef struct {
    csv_row *rows;
    size_t   n;
} csv_table;

/* Parse a NUL-terminated CSV document. Never returns NULL (empty table
 * for empty input). Caller frees with csv_free. */
csv_table *csv_parse(const char *text);
void       csv_free(csv_table *t);

/* Append one CSV row (with proper quoting) + '\n' to sb. */
void csv_write_row(strbuf *sb, const char *const *fields, size_t n);

#endif
