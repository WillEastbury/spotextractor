#include "csv.h"
#include <stdlib.h>
#include <string.h>

static void row_push(csv_row *r, size_t *cap, char *field)
{
    if (r->n == *cap) {
        *cap = *cap ? *cap * 2 : 8;
        r->fields = xrealloc(r->fields, *cap * sizeof(char *));
    }
    r->fields[r->n++] = field;
}

static void table_push(csv_table *t, size_t *cap, csv_row row)
{
    if (t->n == *cap) {
        *cap = *cap ? *cap * 2 : 16;
        t->rows = xrealloc(t->rows, *cap * sizeof(csv_row));
    }
    t->rows[t->n++] = row;
}

csv_table *csv_parse(const char *text)
{
    csv_table *t = xcalloc(1, sizeof *t);
    size_t tcap = 0;

    const char *p = text;
    if (!p) return t;

    int in_row = 0;            /* have we started any field on this row? */
    csv_row row = {0};
    size_t rcap = 0;
    strbuf field; sb_init(&field);

    while (*p) {
        char c = *p;
        if (c == '"') {
            in_row = 1;
            p++;
            for (;;) {
                if (*p == '\0') break;
                if (*p == '"') {
                    if (p[1] == '"') { sb_putc(&field, '"'); p += 2; continue; }
                    p++;            /* closing quote */
                    break;
                }
                sb_putc(&field, *p++);
            }
        } else if (c == ',') {
            in_row = 1;
            row_push(&row, &rcap, xstrdup(field.data));
            sb_reset(&field);
            p++;
        } else if (c == '\r') {
            p++;                    /* swallow, handle on \n or EOL */
        } else if (c == '\n') {
            row_push(&row, &rcap, xstrdup(field.data));
            sb_reset(&field);
            table_push(t, &tcap, row);
            row = (csv_row){0};
            rcap = 0;
            in_row = 0;
            p++;
        } else {
            in_row = 1;
            sb_putc(&field, *p++);
        }
    }

    /* Flush trailing field/row if the file didn't end with a newline,
     * or if a final field was started. */
    if (in_row || field.len > 0 || row.n > 0) {
        row_push(&row, &rcap, xstrdup(field.data));
        table_push(t, &tcap, row);
    }

    sb_free(&field);
    return t;
}

void csv_free(csv_table *t)
{
    if (!t) return;
    for (size_t i = 0; i < t->n; i++) {
        for (size_t j = 0; j < t->rows[i].n; j++)
            free(t->rows[i].fields[j]);
        free(t->rows[i].fields);
    }
    free(t->rows);
    free(t);
}

static int needs_quote(const char *s)
{
    for (const char *p = s; *p; p++)
        if (*p == ',' || *p == '"' || *p == '\n' || *p == '\r')
            return 1;
    return 0;
}

void csv_write_row(strbuf *sb, const char *const *fields, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        if (i) sb_putc(sb, ',');
        const char *f = fields[i] ? fields[i] : "";
        if (needs_quote(f)) {
            sb_putc(sb, '"');
            for (const char *p = f; *p; p++) {
                if (*p == '"') sb_putc(sb, '"');
                sb_putc(sb, *p);
            }
            sb_putc(sb, '"');
        } else {
            sb_append(sb, f);
        }
    }
    sb_putc(sb, '\n');
}
