#ifndef SPOTEXTRACTOR_JSON_H
#define SPOTEXTRACTOR_JSON_H

#include <stddef.h>

typedef enum {
    JSON_NULL,
    JSON_BOOL,
    JSON_NUMBER,
    JSON_STRING,
    JSON_ARRAY,
    JSON_OBJECT
} json_type;

typedef struct json_value json_value;

struct json_member {
    char       *key;
    json_value *value;
};

struct json_value {
    json_type type;
    union {
        int     boolean;          /* JSON_BOOL  */
        double  number;           /* JSON_NUMBER */
        char   *string;           /* JSON_STRING (UTF-8, NUL-terminated) */
        struct {                  /* JSON_ARRAY */
            json_value **items;
            size_t       count;
        } array;
        struct {                  /* JSON_OBJECT */
            struct json_member *members;
            size_t              count;
        } object;
    } u;
};

/* Parse a NUL-terminated JSON document. Returns NULL on syntax error. */
json_value *json_parse(const char *text);

void json_free(json_value *v);

/* Accessors — all tolerant of NULL and wrong type. */
const json_value *json_obj_get(const json_value *obj, const char *key);
size_t            json_arr_size(const json_value *arr);
const json_value *json_arr_get(const json_value *arr, size_t i);

/* Typed value extraction (return defaults on type mismatch / NULL). */
const char *json_as_string(const json_value *v);      /* NULL if not string */
double      json_as_number(const json_value *v, double dflt);
int         json_as_bool(const json_value *v, int dflt);
int         json_is_null(const json_value *v);

/* Convenience: obj.key chained string / number. */
const char *json_obj_string(const json_value *obj, const char *key);

#endif
