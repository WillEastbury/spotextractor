#include "spotify.h"
#include "util.h"
#include "http.h"
#include "json.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define API "https://api.spotify.com/v1"

/* ------------------------------------------------------------------ *
 * track_list
 * ------------------------------------------------------------------ */

void track_list_init(track_list *l) { l->items = NULL; l->n = l->cap = 0; }

track *track_list_push(track_list *l)
{
    if (l->n == l->cap) {
        l->cap = l->cap ? l->cap * 2 : 64;
        l->items = xrealloc(l->items, l->cap * sizeof(track));
    }
    track *t = &l->items[l->n++];
    memset(t, 0, sizeof *t);
    return t;
}

void track_list_free(track_list *l)
{
    for (size_t i = 0; i < l->n; i++) {
        free(l->items[i].uri);
        free(l->items[i].id);
        free(l->items[i].name);
        free(l->items[i].artist);
        free(l->items[i].artist_id);
        free(l->items[i].album);
        free(l->items[i].genre);
    }
    free(l->items);
    l->items = NULL;
    l->n = l->cap = 0;
}

char *track_duration_str(int duration_ms)
{
    int total = duration_ms / 1000;
    int min = total / 60;
    int sec = total % 60;
    strbuf sb; sb_init(&sb);
    sb_appendf(&sb, "%d:%02d", min, sec);
    return sb_detach(&sb);
}

/* ------------------------------------------------------------------ *
 * Tiny string->string hash map (FNV-1a, open addressing).
 * ------------------------------------------------------------------ */

typedef struct { char **keys; char **vals; size_t cap, n; } smap;

static void smap_init(smap *m, size_t cap)
{
    m->cap = cap < 16 ? 16 : cap;
    m->n = 0;
    m->keys = xcalloc(m->cap, sizeof(char *));
    m->vals = xcalloc(m->cap, sizeof(char *));
}

static size_t fnv(const char *s, size_t cap)
{
    uint64_t h = 1469598103934665603ULL;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++)
        h = (h ^ *p) * 1099511628211ULL;
    return (size_t)(h & (cap - 1));
}

static void smap_grow(smap *m);

/* Insert or update. val may be NULL. Copies key/val. */
static void smap_put(smap *m, const char *key, const char *val)
{
    if (m->n * 2 >= m->cap) smap_grow(m);
    size_t i = fnv(key, m->cap);
    while (m->keys[i]) {
        if (!strcmp(m->keys[i], key)) {
            free(m->vals[i]);
            m->vals[i] = val ? xstrdup(val) : NULL;
            return;
        }
        i = (i + 1) & (m->cap - 1);
    }
    m->keys[i] = xstrdup(key);
    m->vals[i] = val ? xstrdup(val) : NULL;
    m->n++;
}

static void smap_grow(smap *m)
{
    smap big;
    smap_init(&big, m->cap * 2);
    for (size_t i = 0; i < m->cap; i++)
        if (m->keys[i]) smap_put(&big, m->keys[i], m->vals[i]);
    for (size_t i = 0; i < m->cap; i++) { free(m->keys[i]); free(m->vals[i]); }
    free(m->keys); free(m->vals);
    *m = big;
}

static const char *smap_get(smap *m, const char *key)
{
    if (!m->cap) return NULL;
    size_t i = fnv(key, m->cap);
    while (m->keys[i]) {
        if (!strcmp(m->keys[i], key)) return m->vals[i];
        i = (i + 1) & (m->cap - 1);
    }
    return NULL;
}

static int smap_has(smap *m, const char *key)
{
    if (!m->cap) return 0;
    size_t i = fnv(key, m->cap);
    while (m->keys[i]) {
        if (!strcmp(m->keys[i], key)) return 1;
        i = (i + 1) & (m->cap - 1);
    }
    return 0;
}

static void smap_free(smap *m)
{
    for (size_t i = 0; i < m->cap; i++) { free(m->keys[i]); free(m->vals[i]); }
    free(m->keys); free(m->vals);
    m->keys = m->vals = NULL; m->cap = m->n = 0;
}

/* ------------------------------------------------------------------ *
 * API call helper
 * ------------------------------------------------------------------ */

/* Perform an API call. On success returns 0 and sets *status; if the
 * response body is non-empty JSON, *out is the parsed value (else NULL).
 * Caller json_free()s *out. Returns -1 on transport failure. */
static int api_call(const char *token, const char *method, const char *url,
                    const char *body, json_value **out, long *status)
{
    http_request req = {0};
    http_response resp = {0};
    req.method = method;
    req.url = url;
    req.bearer = token;
    if (body) {
        req.content_type = "application/json";
        req.body = body;
        req.body_len = strlen(body);
    }
    if (out) *out = NULL;
    if (http_do(&req, &resp) != 0) return -1;
    *status = resp.status;
    if (out && resp.body && resp.body[0])
        *out = json_parse(resp.body);
    http_response_free(&resp);
    return 0;
}

/* Print a concise error from an API JSON error envelope. */
static void api_warn(const char *what, long status, json_value *v)
{
    const json_value *e = json_obj_get(v, "error");
    const char *msg = json_obj_string(e, "message");
    warnx_("%s failed (HTTP %ld)%s%s", what, status,
           msg ? ": " : "", msg ? msg : "");
}

/* ------------------------------------------------------------------ *
 * Liked songs
 * ------------------------------------------------------------------ */

static void fill_track_from_obj(const json_value *tr, track *t)
{
    const char *s;
    if ((s = json_obj_string(tr, "uri"))) t->uri = xstrdup(s);
    if ((s = json_obj_string(tr, "id")))  t->id  = xstrdup(s);
    if ((s = json_obj_string(tr, "name"))) t->name = xstrdup(s);

    const json_value *artists = json_obj_get(tr, "artists");
    size_t na = json_arr_size(artists);
    strbuf names; sb_init(&names);
    for (size_t i = 0; i < na; i++) {
        const json_value *a = json_arr_get(artists, i);
        const char *an = json_obj_string(a, "name");
        if (an) { if (names.len) sb_append(&names, ", "); sb_append(&names, an); }
        if (i == 0) {
            const char *aid = json_obj_string(a, "id");
            if (aid) t->artist_id = xstrdup(aid);
        }
    }
    t->artist = sb_detach(&names);

    const json_value *album = json_obj_get(tr, "album");
    if ((s = json_obj_string(album, "name"))) t->album = xstrdup(s);
    const char *rel = json_obj_string(album, "release_date");
    if (rel && strlen(rel) >= 4) {
        char y[5] = {0};
        memcpy(y, rel, 4);
        t->year = atoi(y);
    }
    t->duration_ms = (int)json_as_number(json_obj_get(tr, "duration_ms"), 0);
}

/* Resolve genres for all tracks: collect unique artist ids, batch
 * GET /artists?ids=..., store first/joined genres, assign to tracks. */
static void resolve_genres(const char *token, track_list *out)
{
    smap genres; smap_init(&genres, 256);

    /* Collect unique artist ids in order. */
    char **ids = xmalloc(out->n * sizeof(char *));
    size_t nids = 0;
    for (size_t i = 0; i < out->n; i++) {
        const char *aid = out->items[i].artist_id;
        if (aid && !smap_has(&genres, aid)) {
            smap_put(&genres, aid, NULL);   /* mark seen */
            ids[nids++] = (char *)aid;
        }
    }

    for (size_t base = 0; base < nids; base += 50) {
        size_t cnt = (nids - base < 50) ? (nids - base) : 50;
        strbuf url; sb_init(&url);
        sb_appendf(&url, "%s/artists?ids=", API);
        for (size_t j = 0; j < cnt; j++) {
            if (j) sb_append(&url, "%2C");   /* comma */
            sb_append(&url, ids[base + j]);
        }
        json_value *v = NULL; long st = 0;
        if (api_call(token, "GET", url.data, NULL, &v, &st) == 0 && st / 100 == 2) {
            const json_value *arr = json_obj_get(v, "artists");
            size_t m = json_arr_size(arr);
            for (size_t j = 0; j < m; j++) {
                const json_value *a = json_arr_get(arr, j);
                const char *aid = json_obj_string(a, "id");
                if (!aid) continue;
                const json_value *gs = json_obj_get(a, "genres");
                strbuf g; sb_init(&g);
                size_t ng = json_arr_size(gs);
                for (size_t k = 0; k < ng; k++) {
                    const char *gn = json_as_string(json_arr_get(gs, k));
                    if (gn) { if (g.len) sb_append(&g, "; "); sb_append(&g, gn); }
                }
                smap_put(&genres, aid, g.data);
                sb_free(&g);
            }
        } else {
            api_warn("artist genre lookup", st, v);
        }
        json_free(v);
        sb_free(&url);
    }

    for (size_t i = 0; i < out->n; i++) {
        const char *aid = out->items[i].artist_id;
        const char *g = aid ? smap_get(&genres, aid) : NULL;
        out->items[i].genre = xstrdup(g ? g : "");
    }

    free(ids);
    smap_free(&genres);
}

int spotify_get_liked(const char *token, track_list *out)
{
    int offset = 0;
    const int limit = 50;
    for (;;) {
        strbuf url; sb_init(&url);
        sb_appendf(&url, "%s/me/tracks?limit=%d&offset=%d", API, limit, offset);
        json_value *v = NULL; long st = 0;
        int rc = api_call(token, "GET", url.data, NULL, &v, &st);
        sb_free(&url);
        if (rc != 0) { json_free(v); return -1; }
        if (st / 100 != 2) { api_warn("fetch liked songs", st, v); json_free(v); return -1; }

        const json_value *items = json_obj_get(v, "items");
        size_t cnt = json_arr_size(items);
        for (size_t i = 0; i < cnt; i++) {
            const json_value *it = json_arr_get(items, i);
            const json_value *tr = json_obj_get(it, "track");
            if (!tr || json_is_null(tr)) continue;
            track *t = track_list_push(out);
            fill_track_from_obj(tr, t);
        }
        int total = (int)json_as_number(json_obj_get(v, "total"), 0);
        json_free(v);

        offset += limit;
        if ((int)cnt < limit || offset >= total) break;
    }

    if (out->n > 0) resolve_genres(token, out);
    return 0;
}

/* ------------------------------------------------------------------ *
 * User / playlist / library mutations
 * ------------------------------------------------------------------ */

char *spotify_me_id(const char *token)
{
    strbuf url; sb_init(&url);
    sb_appendf(&url, "%s/me", API);
    json_value *v = NULL; long st = 0;
    int rc = api_call(token, "GET", url.data, NULL, &v, &st);
    sb_free(&url);
    char *id = NULL;
    if (rc == 0 && st / 100 == 2) {
        const char *s = json_obj_string(v, "id");
        if (s) id = xstrdup(s);
    } else {
        api_warn("get current user", st, v);
    }
    json_free(v);
    return id;
}

char *spotify_create_playlist(const char *token, const char *user_id,
                              const char *name, int is_public,
                              const char *description)
{
    strbuf body; sb_init(&body);
    sb_append(&body, "{\"name\":");
    sb_append_json_string(&body, name);
    sb_appendf(&body, ",\"public\":%s", is_public ? "true" : "false");
    if (description && description[0]) {
        sb_append(&body, ",\"description\":");
        sb_append_json_string(&body, description);
    }
    sb_putc(&body, '}');

    char *euser = url_encode(user_id);
    strbuf url; sb_init(&url);
    sb_appendf(&url, "%s/users/%s/playlists", API, euser);
    free(euser);

    json_value *v = NULL; long st = 0;
    int rc = api_call(token, "POST", url.data, body.data, &v, &st);
    sb_free(&url); sb_free(&body);

    char *pid = NULL;
    if (rc == 0 && st / 100 == 2) {
        const char *s = json_obj_string(v, "id");
        if (s) pid = xstrdup(s);
    } else {
        api_warn("create playlist", st, v);
    }
    json_free(v);
    return pid;
}

int spotify_playlist_add(const char *token, const char *playlist_id,
                         const char *const *uris, size_t n)
{
    char *epid = url_encode(playlist_id);
    strbuf url; sb_init(&url);
    sb_appendf(&url, "%s/playlists/%s/tracks", API, epid);
    free(epid);

    int rc = 0;
    for (size_t base = 0; base < n; base += 100) {
        size_t cnt = (n - base < 100) ? (n - base) : 100;
        strbuf body; sb_init(&body);
        sb_append(&body, "{\"uris\":[");
        for (size_t j = 0; j < cnt; j++) {
            if (j) sb_putc(&body, ',');
            sb_append_json_string(&body, uris[base + j]);
        }
        sb_append(&body, "]}");
        json_value *v = NULL; long st = 0;
        int r = api_call(token, "POST", url.data, body.data, &v, &st);
        sb_free(&body);
        if (r != 0 || st / 100 != 2) { api_warn("add tracks to playlist", st, v); rc = -1; }
        json_free(v);
        if (rc != 0) break;
    }
    sb_free(&url);
    return rc;
}

int spotify_remove_liked(const char *token, const char *const *ids, size_t n)
{
    strbuf url; sb_init(&url);
    sb_appendf(&url, "%s/me/tracks", API);

    int rc = 0;
    for (size_t base = 0; base < n; base += 50) {
        size_t cnt = (n - base < 50) ? (n - base) : 50;
        strbuf body; sb_init(&body);
        sb_append(&body, "{\"ids\":[");
        for (size_t j = 0; j < cnt; j++) {
            if (j) sb_putc(&body, ',');
            sb_append_json_string(&body, ids[base + j]);
        }
        sb_append(&body, "]}");
        json_value *v = NULL; long st = 0;
        int r = api_call(token, "DELETE", url.data, body.data, &v, &st);
        sb_free(&body);
        if (r != 0 || st / 100 != 2) { api_warn("remove liked songs", st, v); rc = -1; }
        json_free(v);
        if (rc != 0) break;
    }
    sb_free(&url);
    return rc;
}

char *spotify_search_track(const char *token, const char *name,
                           const char *artist)
{
    strbuf q; sb_init(&q);
    sb_appendf(&q, "track:%s", name);
    if (artist && artist[0]) sb_appendf(&q, " artist:%s", artist);
    char *eq = url_encode(q.data);
    sb_free(&q);

    strbuf url; sb_init(&url);
    sb_appendf(&url, "%s/search?q=%s&type=track&limit=1", API, eq);
    free(eq);

    json_value *v = NULL; long st = 0;
    int rc = api_call(token, "GET", url.data, NULL, &v, &st);
    sb_free(&url);

    char *uri = NULL;
    if (rc == 0 && st / 100 == 2) {
        const json_value *items = json_obj_get(json_obj_get(v, "tracks"), "items");
        const json_value *first = json_arr_get(items, 0);
        const char *s = json_obj_string(first, "uri");
        if (s) uri = xstrdup(s);
    } else {
        api_warn("search track", st, v);
    }
    json_free(v);
    return uri;
}
