#include "oauth.h"
#include "util.h"
#include "http.h"
#include "json.h"
#include "sha256.h"
#include "b64.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/wait.h>

#define AUTH_URL  "https://accounts.spotify.com/authorize"
#define TOKEN_URL "https://accounts.spotify.com/api/token"
#define SCOPES "user-library-read user-library-modify " \
               "playlist-modify-private playlist-modify-public"

/* ------------------------------------------------------------------ *
 * Token store
 * ------------------------------------------------------------------ */

typedef struct {
    char     *client_id;
    char     *access_token;
    char     *refresh_token;
    char     *scope;
    long long expires_at;     /* epoch seconds */
} token_set;

static void token_free(token_set *t)
{
    if (!t) return;
    free(t->client_id);
    free(t->access_token);
    free(t->refresh_token);
    free(t->scope);
    free(t);
}

static char *token_path(void)
{
    char *dir = config_dir();
    char *p = path_join(dir, "token.json");
    free(dir);
    return p;
}

static void json_escape(strbuf *sb, const char *s)
{
    sb_putc(sb, '"');
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        switch (*p) {
            case '"':  sb_append(sb, "\\\""); break;
            case '\\': sb_append(sb, "\\\\"); break;
            case '\n': sb_append(sb, "\\n");  break;
            case '\r': sb_append(sb, "\\r");  break;
            case '\t': sb_append(sb, "\\t");  break;
            default:
                if (*p < 0x20) sb_appendf(sb, "\\u%04x", *p);
                else sb_putc(sb, (char)*p);
        }
    }
    sb_putc(sb, '"');
}

static int token_save(const token_set *t)
{
    strbuf sb; sb_init(&sb);
    sb_append(&sb, "{\n  \"client_id\": ");
    json_escape(&sb, t->client_id ? t->client_id : "");
    sb_append(&sb, ",\n  \"access_token\": ");
    json_escape(&sb, t->access_token ? t->access_token : "");
    sb_append(&sb, ",\n  \"refresh_token\": ");
    json_escape(&sb, t->refresh_token ? t->refresh_token : "");
    sb_append(&sb, ",\n  \"scope\": ");
    json_escape(&sb, t->scope ? t->scope : "");
    sb_appendf(&sb, ",\n  \"expires_at\": %lld\n}\n", t->expires_at);

    char *path = token_path();
    int rc = write_file_mode(path, sb.data, sb.len, 0600);
    if (rc != 0) warnx_("cannot write token file %s: %s", path, strerror(errno));
    free(path);
    sb_free(&sb);
    return rc;
}

static token_set *token_load(void)
{
    char *path = token_path();
    char *text = read_file(path, NULL);
    free(path);
    if (!text) return NULL;
    json_value *v = json_parse(text);
    free(text);
    if (!v) return NULL;

    token_set *t = xcalloc(1, sizeof *t);
    const char *s;
    if ((s = json_obj_string(v, "client_id")))     t->client_id     = xstrdup(s);
    if ((s = json_obj_string(v, "access_token")))   t->access_token  = xstrdup(s);
    if ((s = json_obj_string(v, "refresh_token")))  t->refresh_token = xstrdup(s);
    if ((s = json_obj_string(v, "scope")))          t->scope         = xstrdup(s);
    t->expires_at = (long long)json_as_number(json_obj_get(v, "expires_at"), 0);
    json_free(v);
    return t;
}

/* ------------------------------------------------------------------ *
 * PKCE helpers
 * ------------------------------------------------------------------ */

/* Generate a base64url string from `nbytes` of OS randomness. */
static char *random_b64url(size_t nbytes)
{
    uint8_t *buf = xmalloc(nbytes);
    if (random_bytes(buf, nbytes) != 0)
        die("cannot read /dev/urandom for secure randomness");
    char *s = b64url_encode(buf, nbytes);
    free(buf);
    return s;
}

static char *pkce_challenge(const char *verifier)
{
    uint8_t digest[SHA256_DIGEST_LEN];
    sha256(verifier, strlen(verifier), digest);
    return b64url_encode(digest, sizeof digest);
}

/* ------------------------------------------------------------------ *
 * Token endpoint
 * ------------------------------------------------------------------ */

static void form_add(strbuf *sb, const char *k, const char *v)
{
    if (sb->len) sb_putc(sb, '&');
    char *ek = url_encode(k), *ev = url_encode(v);
    sb_appendf(sb, "%s=%s", ek, ev);
    free(ek); free(ev);
}

/* POST a form to the token endpoint, parse the JSON, fill the token_set.
 * Keeps existing refresh_token if the response omits one. Returns 0 ok. */
static int token_request(const char *form, token_set *t)
{
    http_request req = {0};
    http_response resp = {0};
    req.method = "POST";
    req.url = TOKEN_URL;
    req.content_type = "application/x-www-form-urlencoded";
    req.body = form;
    req.body_len = strlen(form);

    if (http_do(&req, &resp) != 0) return -1;

    int rc = -1;
    json_value *v = json_parse(resp.body ? resp.body : "");
    if (resp.status / 100 != 2) {
        const char *err = v ? json_obj_string(v, "error_description") : NULL;
        if (!err && v) err = json_obj_string(v, "error");
        if (err) {
            warnx_("token request failed (HTTP %ld): %s", resp.status, err);
        } else {
            warnx_("token request failed (HTTP %ld)", resp.status);
        }
        goto done;
    }
    if (!v) { warnx_("token endpoint returned invalid JSON"); goto done; }

    const char *at = json_obj_string(v, "access_token");
    if (!at) { warnx_("token response missing access_token"); goto done; }
    free(t->access_token);
    t->access_token = xstrdup(at);

    const char *rt = json_obj_string(v, "refresh_token");
    if (rt) { free(t->refresh_token); t->refresh_token = xstrdup(rt); }

    const char *sc = json_obj_string(v, "scope");
    if (sc) { free(t->scope); t->scope = xstrdup(sc); }

    double expires_in = json_as_number(json_obj_get(v, "expires_in"), 3600);
    t->expires_at = (long long)time(NULL) + (long long)expires_in;
    rc = 0;
done:
    json_free(v);
    http_response_free(&resp);
    return rc;
}

/* ------------------------------------------------------------------ *
 * Loopback redirect server
 * ------------------------------------------------------------------ */

static char *query_param(const char *query, const char *key)
{
    size_t klen = strlen(key);
    const char *p = query;
    while (p && *p) {
        const char *amp = strchr(p, '&');
        size_t seglen = amp ? (size_t)(amp - p) : strlen(p);
        if (seglen > klen && !strncmp(p, key, klen) && p[klen] == '=')
            return url_decode(p + klen + 1, seglen - klen - 1);
        if (!amp) break;
        p = amp + 1;
    }
    return NULL;
}

static const char *RESP_OK =
"HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nConnection: close\r\n"
"Content-Length: 116\r\n\r\n"
"<html><body style='font-family:sans-serif'><h2>spotextractor</h2>"
"<p>Authorized. You can close this tab.</p></body></html>";

static const char *RESP_ERR =
"HTTP/1.1 400 Bad Request\r\nContent-Type: text/html\r\nConnection: close\r\n"
"Content-Length: 96\r\n\r\n"
"<html><body style='font-family:sans-serif'><h2>spotextractor</h2>"
"<p>Authorization failed.</p></body></html>";

/* Block until the browser hits the redirect; extract ?code= (validating
 * state). Returns malloc'd code, or NULL on error/denied. */
static char *wait_for_code(int port, const char *expect_state)
{
    int srv = socket(AF_INET, SOCK_STREAM, 0);
    if (srv < 0) { warnx_("socket: %s", strerror(errno)); return NULL; }
    int one = 1;
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);

    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_port = htons((uint16_t)port);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(srv, (struct sockaddr *)&addr, sizeof addr) != 0) {
        warnx_("cannot bind 127.0.0.1:%d: %s", port, strerror(errno));
        close(srv);
        return NULL;
    }
    if (listen(srv, 1) != 0) { warnx_("listen: %s", strerror(errno)); close(srv); return NULL; }

    char *code = NULL;
    for (;;) {
        int cli = accept(srv, NULL, NULL);
        if (cli < 0) { if (errno == EINTR) continue; break; }

        /* Read the request line (and a bit more); the target fits easily. */
        char buf[8192];
        size_t n = 0;
        while (n < sizeof buf - 1) {
            ssize_t r = read(cli, buf + n, sizeof buf - 1 - n);
            if (r <= 0) break;
            n += (size_t)r;
            if (memmem(buf, n, "\r\n", 2)) break;
        }
        buf[n] = '\0';

        /* Parse: GET /path?query HTTP/1.1 */
        char *target = NULL;
        if (!strncmp(buf, "GET ", 4)) {
            target = buf + 4;
            char *sp = strchr(target, ' ');
            if (sp) *sp = '\0';
        }
        char *query = target ? strchr(target, '?') : NULL;

        char *err = NULL, *state = NULL, *got = NULL;
        if (query) {
            query++;
            err = query_param(query, "error");
            state = query_param(query, "state");
            got = query_param(query, "code");
        }

        int ok = 0;
        if (got && state && expect_state && !strcmp(state, expect_state) && !err) {
            code = got; got = NULL; ok = 1;
        } else if (err) {
            warnx_("authorization denied: %s", err);
        } else if (got && (!state || !expect_state || strcmp(state, expect_state))) {
            warnx_("state mismatch — possible CSRF; ignoring response");
        }

        const char *r = ok ? RESP_OK : RESP_ERR;
        (void)!write(cli, r, strlen(r));
        close(cli);
        free(err); free(state); free(got);
        if (ok || code) break;
        /* otherwise keep listening for a valid hit */
        break;
    }
    close(srv);
    return code;
}

/* ------------------------------------------------------------------ *
 * Browser launch (best-effort)
 * ------------------------------------------------------------------ */

static void open_browser(const char *url)
{
    const char *openers[] = { "xdg-open", "open", NULL };
    for (int i = 0; openers[i]; i++) {
        pid_t pid = fork();
        if (pid == 0) {
            /* silence the opener */
            int devnull = open("/dev/null", O_WRONLY);
            if (devnull >= 0) { dup2(devnull, 1); dup2(devnull, 2); }
            execlp(openers[i], openers[i], url, (char *)NULL);
            _exit(127);
        } else if (pid > 0) {
            int st = 0;
            waitpid(pid, &st, 0);
            if (WIFEXITED(st) && WEXITSTATUS(st) == 0) return;
        }
    }
}

/* ------------------------------------------------------------------ *
 * Public API
 * ------------------------------------------------------------------ */

int oauth_login(const app_config *cfg)
{
    if (!cfg->client_id || !cfg->client_id[0]) {
        warnx_("no Spotify client id configured.");
        warnx_("set SPOTEXTRACTOR_CLIENT_ID or add 'client_id = ...' to the config file.");
        return 1;
    }

    int port;
    char *path;
    if (config_parse_redirect(cfg->redirect_uri, &port, &path) != 0) {
        warnx_("invalid redirect_uri: %s", cfg->redirect_uri);
        return 1;
    }
    free(path);

    char *verifier = random_b64url(64);
    char *challenge = pkce_challenge(verifier);
    char *state = random_b64url(24);

    char *e_redirect = url_encode(cfg->redirect_uri);
    char *e_scope = url_encode(SCOPES);
    char *e_state = url_encode(state);

    strbuf url; sb_init(&url);
    sb_appendf(&url, "%s?client_id=%s&response_type=code&redirect_uri=%s"
                     "&code_challenge_method=S256&code_challenge=%s"
                     "&scope=%s&state=%s",
               AUTH_URL, cfg->client_id, e_redirect, challenge, e_scope, e_state);
    free(e_redirect); free(e_scope); free(e_state);

    printf("Open this URL in your browser to authorize spotextractor:\n\n%s\n\n",
           url.data);
    printf("Waiting for the redirect on 127.0.0.1:%d ...\n", port);
    fflush(stdout);
    open_browser(url.data);

    char *code = wait_for_code(port, state);
    sb_free(&url);

    int rc = 1;
    if (!code) {
        warnx_("did not receive an authorization code");
        goto cleanup;
    }

    strbuf form; sb_init(&form);
    form_add(&form, "grant_type", "authorization_code");
    form_add(&form, "code", code);
    form_add(&form, "redirect_uri", cfg->redirect_uri);
    form_add(&form, "client_id", cfg->client_id);
    form_add(&form, "code_verifier", verifier);

    token_set t = {0};
    t.client_id = xstrdup(cfg->client_id);
    if (token_request(form.data, &t) == 0 && token_save(&t) == 0) {
        printf("Authorized successfully. Tokens stored.\n");
        rc = 0;
    }
    sb_free(&form);
    free(t.client_id); free(t.access_token); free(t.refresh_token); free(t.scope);

cleanup:
    free(code); free(verifier); free(challenge); free(state);
    return rc;
}

char *oauth_access_token(void)
{
    token_set *t = token_load();
    if (!t) {
        warnx_("not logged in — run: spotextractor auth login");
        return NULL;
    }
    char *result = NULL;
    long long now = (long long)time(NULL);
    if (t->access_token && now < t->expires_at - 60) {
        result = xstrdup(t->access_token);
    } else if (t->refresh_token && t->client_id) {
        strbuf form; sb_init(&form);
        form_add(&form, "grant_type", "refresh_token");
        form_add(&form, "refresh_token", t->refresh_token);
        form_add(&form, "client_id", t->client_id);
        if (token_request(form.data, t) == 0) {
            token_save(t);
            result = xstrdup(t->access_token);
        } else {
            warnx_("token refresh failed — run: spotextractor auth login");
        }
        sb_free(&form);
    } else {
        warnx_("stored token incomplete — run: spotextractor auth login");
    }
    token_free(t);
    return result;
}

int oauth_status(void)
{
    token_set *t = token_load();
    if (!t || !t->access_token) {
        printf("Not logged in.\n");
        token_free(t);
        return 0;
    }
    long long now = (long long)time(NULL);
    long long secs = t->expires_at - now;
    printf("Logged in.\n");
    printf("  client id : %s\n", t->client_id ? t->client_id : "(unknown)");
    printf("  scope     : %s\n", t->scope ? t->scope : "(unknown)");
    if (secs > 0)
        printf("  token     : valid for %lld min\n", secs / 60);
    else
        printf("  token     : expired (will refresh on next use)\n");
    printf("  refresh   : %s\n", t->refresh_token ? "available" : "missing");
    token_free(t);
    return 0;
}

int oauth_logout(void)
{
    char *path = token_path();
    if (unlink(path) == 0)
        printf("Logged out (removed %s).\n", path);
    else if (errno == ENOENT)
        printf("Already logged out.\n");
    else
        warnx_("cannot remove %s: %s", path, strerror(errno));
    free(path);
    return 0;
}
