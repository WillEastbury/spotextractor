#ifndef SPOTEXTRACTOR_B64_H
#define SPOTEXTRACTOR_B64_H

#include <stddef.h>
#include <stdint.h>

/* Standard base64 encode -> malloc'd NUL-terminated string. */
char *b64_encode(const uint8_t *data, size_t len);

/* base64url encode WITHOUT padding (RFC 4648 §5) -> malloc'd string.
 * Used for PKCE code challenge. */
char *b64url_encode(const uint8_t *data, size_t len);

#endif
