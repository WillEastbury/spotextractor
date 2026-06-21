#ifndef SPOTEXTRACTOR_HTTP_H
#define SPOTEXTRACTOR_HTTP_H

#include <stddef.h>

typedef struct {
    long   status;    /* HTTP status code (0 if transport failed)      */
    char  *body;      /* malloc'd, NUL-terminated response body        */
    size_t body_len;
} http_response;

typedef struct {
    const char  *method;        /* "GET","POST","PUT","DELETE"          */
    const char  *url;
    const char  *bearer;        /* optional OAuth access token          */
    const char  *content_type;  /* optional, e.g. "application/json"    */
    const void  *body;          /* optional request body                */
    size_t       body_len;
    const char **headers;       /* optional NULL-terminated extra hdrs  */
} http_request;

/* Perform an HTTPS request by invoking `curl`. The bearer token and all
 * headers are passed via a 0600 config file (curl -K) so they never appear
 * on the process argument list. Returns 0 on success (HTTP completed,
 * status set), -1 on transport failure. Caller frees resp via
 * http_response_free. */
int  http_do(const http_request *req, http_response *resp);
void http_response_free(http_response *resp);

#endif
