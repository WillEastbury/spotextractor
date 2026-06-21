#ifndef SPOTEXTRACTOR_CONFIG_H
#define SPOTEXTRACTOR_CONFIG_H

/* Application configuration: Spotify client id and OAuth redirect URI.
 *
 * Resolution order (first wins):
 *   1. environment: SPOTEXTRACTOR_CLIENT_ID / SPOTEXTRACTOR_REDIRECT_URI
 *   2. config file: $XDG_CONFIG_HOME/spotextractor/config (key = value)
 *   3. built-in default for the redirect URI only.
 */
typedef struct {
    char *client_id;     /* required for `auth login`            */
    char *redirect_uri;  /* e.g. http://127.0.0.1:8888/callback  */
} app_config;

/* Load configuration. Always returns a valid struct (fields may be NULL
 * if unset). Caller frees with config_free. */
app_config config_load(void);
void       config_free(app_config *c);

/* Parse the loopback port and path out of a redirect URI of the form
 * http://127.0.0.1:PORT/PATH. Returns 0 on success. *path is malloc'd. */
int config_parse_redirect(const char *uri, int *port, char **path);

#endif
