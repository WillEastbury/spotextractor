#include "json.h"
#include "util.h"

#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ *
 * Recursive-descent JSON parser producing a small DOM.
 * ------------------------------------------------------------------ */

typedef struct {
    const char *p;
    int         ok;
} parser;

static json_value *parse_value(parser *ps);

static void skip_ws(parser *ps)
{
    while (*ps->p == ' ' || *ps->p == '\t' || *ps->p == '\n' || *ps->p == '\r')
        ps->p++;
}

static json_value *new_value(json_type t)
{
    json_value *v = xcalloc(1, sizeof *v);
    v->type = t;
    return v;
}

/* Encode a Unicode code point as UTF-8 into sb. */
static void utf8_encode(strbuf *sb, unsigned cp)
{
    if (cp <= 0x7f) {
        sb_putc(sb, (char)cp);
    } else if (cp <= 0x7ff) {
        sb_putc(sb, (char)(0xc0 | (cp >> 6)));
        sb_putc(sb, (char)(0x80 | (cp & 0x3f)));
    } else if (cp <= 0xffff) {
        sb_putc(sb, (char)(0xe0 | (cp >> 12)));
        sb_putc(sb, (char)(0x80 | ((cp >> 6) & 0x3f)));
        sb_putc(sb, (char)(0x80 | (cp & 0x3f)));
    } else {
        sb_putc(sb, (char)(0xf0 | (cp >> 18)));
        sb_putc(sb, (char)(0x80 | ((cp >> 12) & 0x3f)));
        sb_putc(sb, (char)(0x80 | ((cp >> 6) & 0x3f)));
        sb_putc(sb, (char)(0x80 | (cp & 0x3f)));
    }
}

static int hex4(const char *s, unsigned *out)
{
    unsigned v = 0;
    for (int i = 0; i < 4; i++) {
        char c = s[i];
        v <<= 4;
        if (c >= '0' && c <= '9') v |= (unsigned)(c - '0');
        else if (c >= 'a' && c <= 'f') v |= (unsigned)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') v |= (unsigned)(c - 'A' + 10);
        else return -1;
    }
    *out = v;
    return 0;
}

/* Parse a JSON string (ps->p points at opening quote). Returns malloc'd. */
static char *parse_string_raw(parser *ps)
{
    if (*ps->p != '"') { ps->ok = 0; return NULL; }
    ps->p++;
    strbuf sb; sb_init(&sb);
    while (*ps->p && *ps->p != '"') {
        unsigned char c = (unsigned char)*ps->p;
        if (c == '\\') {
            ps->p++;
            char e = *ps->p;
            switch (e) {
                case '"':  sb_putc(&sb, '"');  break;
                case '\\': sb_putc(&sb, '\\'); break;
                case '/':  sb_putc(&sb, '/');  break;
                case 'b':  sb_putc(&sb, '\b'); break;
                case 'f':  sb_putc(&sb, '\f'); break;
                case 'n':  sb_putc(&sb, '\n'); break;
                case 'r':  sb_putc(&sb, '\r'); break;
                case 't':  sb_putc(&sb, '\t'); break;
                case 'u': {
                    unsigned cp;
                    if (hex4(ps->p + 1, &cp) != 0) { ps->ok = 0; sb_free(&sb); return NULL; }
                    ps->p += 4;
                    if (cp >= 0xd800 && cp <= 0xdbff) {
                        /* high surrogate; expect \uxxxx low surrogate */
                        if (ps->p[1] == '\\' && ps->p[2] == 'u') {
                            unsigned lo;
                            if (hex4(ps->p + 3, &lo) != 0) { ps->ok = 0; sb_free(&sb); return NULL; }
                            if (lo >= 0xdc00 && lo <= 0xdfff) {
                                cp = 0x10000 + ((cp - 0xd800) << 10) + (lo - 0xdc00);
                                ps->p += 6;
                            }
                        }
                    }
                    utf8_encode(&sb, cp);
                    break;
                }
                default: ps->ok = 0; sb_free(&sb); return NULL;
            }
            ps->p++;
        } else if (c < 0x20) {
            ps->ok = 0; sb_free(&sb); return NULL;
        } else {
            sb_putc(&sb, (char)c);
            ps->p++;
        }
    }
    if (*ps->p != '"') { ps->ok = 0; sb_free(&sb); return NULL; }
    ps->p++;
    return sb_detach(&sb);
}

static json_value *parse_string(parser *ps)
{
    char *s = parse_string_raw(ps);
    if (!ps->ok) return NULL;
    json_value *v = new_value(JSON_STRING);
    v->u.string = s;
    return v;
}

static json_value *parse_number(parser *ps)
{
    char *end;
    double d = strtod(ps->p, &end);
    if (end == ps->p) { ps->ok = 0; return NULL; }
    ps->p = end;
    json_value *v = new_value(JSON_NUMBER);
    v->u.number = d;
    return v;
}

static json_value *parse_array(parser *ps)
{
    ps->p++; /* [ */
    json_value *v = new_value(JSON_ARRAY);
    skip_ws(ps);
    if (*ps->p == ']') { ps->p++; return v; }
    size_t cap = 4;
    v->u.array.items = xmalloc(cap * sizeof(json_value *));
    for (;;) {
        skip_ws(ps);
        json_value *item = parse_value(ps);
        if (!ps->ok) { json_free(v); return NULL; }
        if (v->u.array.count == cap) {
            cap *= 2;
            v->u.array.items = xrealloc(v->u.array.items, cap * sizeof(json_value *));
        }
        v->u.array.items[v->u.array.count++] = item;
        skip_ws(ps);
        if (*ps->p == ',') { ps->p++; continue; }
        if (*ps->p == ']') { ps->p++; break; }
        ps->ok = 0; json_free(v); return NULL;
    }
    return v;
}

static json_value *parse_object(parser *ps)
{
    ps->p++; /* { */
    json_value *v = new_value(JSON_OBJECT);
    skip_ws(ps);
    if (*ps->p == '}') { ps->p++; return v; }
    size_t cap = 4;
    v->u.object.members = xmalloc(cap * sizeof(struct json_member));
    for (;;) {
        skip_ws(ps);
        char *key = parse_string_raw(ps);
        if (!ps->ok) { json_free(v); return NULL; }
        skip_ws(ps);
        if (*ps->p != ':') { ps->ok = 0; free(key); json_free(v); return NULL; }
        ps->p++;
        skip_ws(ps);
        json_value *val = parse_value(ps);
        if (!ps->ok) { free(key); json_free(v); return NULL; }
        if (v->u.object.count == cap) {
            cap *= 2;
            v->u.object.members = xrealloc(v->u.object.members, cap * sizeof(struct json_member));
        }
        v->u.object.members[v->u.object.count].key = key;
        v->u.object.members[v->u.object.count].value = val;
        v->u.object.count++;
        skip_ws(ps);
        if (*ps->p == ',') { ps->p++; continue; }
        if (*ps->p == '}') { ps->p++; break; }
        ps->ok = 0; json_free(v); return NULL;
    }
    return v;
}

static json_value *parse_value(parser *ps)
{
    skip_ws(ps);
    char c = *ps->p;
    switch (c) {
        case '"': return parse_string(ps);
        case '{': return parse_object(ps);
        case '[': return parse_array(ps);
        case 't':
            if (!strncmp(ps->p, "true", 4)) {
                ps->p += 4;
                json_value *v = new_value(JSON_BOOL); v->u.boolean = 1; return v;
            }
            break;
        case 'f':
            if (!strncmp(ps->p, "false", 5)) {
                ps->p += 5;
                json_value *v = new_value(JSON_BOOL); v->u.boolean = 0; return v;
            }
            break;
        case 'n':
            if (!strncmp(ps->p, "null", 4)) {
                ps->p += 4;
                return new_value(JSON_NULL);
            }
            break;
        default:
            if (c == '-' || (c >= '0' && c <= '9'))
                return parse_number(ps);
    }
    ps->ok = 0;
    return NULL;
}

json_value *json_parse(const char *text)
{
    parser ps = { text, 1 };
    json_value *v = parse_value(&ps);
    if (!ps.ok) { json_free(v); return NULL; }
    skip_ws(&ps);
    if (*ps.p != '\0') { json_free(v); return NULL; }
    return v;
}

void json_free(json_value *v)
{
    if (!v) return;
    switch (v->type) {
        case JSON_STRING:
            free(v->u.string);
            break;
        case JSON_ARRAY:
            for (size_t i = 0; i < v->u.array.count; i++)
                json_free(v->u.array.items[i]);
            free(v->u.array.items);
            break;
        case JSON_OBJECT:
            for (size_t i = 0; i < v->u.object.count; i++) {
                free(v->u.object.members[i].key);
                json_free(v->u.object.members[i].value);
            }
            free(v->u.object.members);
            break;
        default: break;
    }
    free(v);
}

/* ------------------------------------------------------------------ *
 * Accessors
 * ------------------------------------------------------------------ */

const json_value *json_obj_get(const json_value *obj, const char *key)
{
    if (!obj || obj->type != JSON_OBJECT) return NULL;
    for (size_t i = 0; i < obj->u.object.count; i++)
        if (!strcmp(obj->u.object.members[i].key, key))
            return obj->u.object.members[i].value;
    return NULL;
}

size_t json_arr_size(const json_value *arr)
{
    if (!arr || arr->type != JSON_ARRAY) return 0;
    return arr->u.array.count;
}

const json_value *json_arr_get(const json_value *arr, size_t i)
{
    if (!arr || arr->type != JSON_ARRAY || i >= arr->u.array.count) return NULL;
    return arr->u.array.items[i];
}

const char *json_as_string(const json_value *v)
{
    if (!v || v->type != JSON_STRING) return NULL;
    return v->u.string;
}

double json_as_number(const json_value *v, double dflt)
{
    if (!v || v->type != JSON_NUMBER) return dflt;
    return v->u.number;
}

int json_as_bool(const json_value *v, int dflt)
{
    if (!v || v->type != JSON_BOOL) return dflt;
    return v->u.boolean;
}

int json_is_null(const json_value *v)
{
    return v && v->type == JSON_NULL;
}

const char *json_obj_string(const json_value *obj, const char *key)
{
    return json_as_string(json_obj_get(obj, key));
}
