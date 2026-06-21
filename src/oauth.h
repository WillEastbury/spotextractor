#ifndef SPOTEXTRACTOR_OAUTH_H
#define SPOTEXTRACTOR_OAUTH_H

#include "config.h"

/* Run the interactive Authorization-Code-with-PKCE flow and persist the
 * resulting tokens (0600). Requires cfg->client_id. Returns 0 on success. */
int oauth_login(const app_config *cfg);

/* Manual/headless variant: print the URL and persist PKCE state; the user
 * completes the exchange later via oauth_complete(). Returns 0 on success. */
int oauth_login_manual(const app_config *cfg);

/* Complete a manual login using the pasted redirect URL or bare code. */
int oauth_complete(const char *input);

/* Return a currently-valid access token (refreshing transparently if it is
 * near expiry), as a malloc'd string, or NULL if not logged in / refresh
 * failed. */
char *oauth_access_token(void);

/* Print human-readable auth status to stdout. Returns 0. */
int oauth_status(void);

/* Remove the stored token file. Returns 0. */
int oauth_logout(void);

#endif
