#include "config.h"
#include "util.h"

#include <stdlib.h>
#include <string.h>

#define DEFAULT_REDIRECT "http://127.0.0.1:8888/callback"

/* Trim leading/trailing ASCII whitespace in place; returns s. */
static char *trim(char *s)
{
    while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') s++;
    size_t n = strlen(s);
    while (n > 0 && (s[n-1] == ' ' || s[n-1] == '\t' ||
                     s[n-1] == '\r' || s[n-1] == '\n')) s[--n] = '\0';
    return s;
}

static void load_file(app_config *c)
{
    char *dir = config_dir();
    char *path = path_join(dir, "config");
    free(dir);
    size_t len = 0;
    char *text = read_file(path, &len);
    free(path);
    if (!text) return;

    char *save = text;
    char *line;
    while ((line = strsep(&save, "\n")) != NULL) {
        char *t = trim(line);
        if (t[0] == '\0' || t[0] == '#') continue;
        char *eq = strchr(t, '=');
        if (!eq) continue;
        *eq = '\0';
        char *key = trim(t);
        char *val = trim(eq + 1);
        if (!c->client_id && !strcmp(key, "client_id"))
            c->client_id = xstrdup(val);
        else if (!c->redirect_uri && !strcmp(key, "redirect_uri"))
            c->redirect_uri = xstrdup(val);
    }
    free(text);
}

app_config config_load(void)
{
    app_config c = {0};
    const char *e;
    if ((e = getenv("SPOTEXTRACTOR_CLIENT_ID")) && e[0])
        c.client_id = xstrdup(e);
    if ((e = getenv("SPOTEXTRACTOR_REDIRECT_URI")) && e[0])
        c.redirect_uri = xstrdup(e);

    load_file(&c);

    if (!c.redirect_uri)
        c.redirect_uri = xstrdup(DEFAULT_REDIRECT);
    return c;
}

void config_free(app_config *c)
{
    if (!c) return;
    free(c->client_id);
    free(c->redirect_uri);
    c->client_id = c->redirect_uri = NULL;
}

int config_parse_redirect(const char *uri, int *port, char **path)
{
    const char *p = strstr(uri, "://");
    if (!p) return -1;
    p += 3;
    /* host */
    const char *host_end = p;
    while (*host_end && *host_end != ':' && *host_end != '/') host_end++;
    int prt = 80;
    const char *rest = host_end;
    if (*host_end == ':') {
        prt = atoi(host_end + 1);
        rest = host_end + 1;
        while (*rest && *rest != '/') rest++;
    }
    if (prt <= 0 || prt > 65535) return -1;
    *port = prt;
    *path = xstrdup((*rest == '/') ? rest : "/");
    return 0;
}
