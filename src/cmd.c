#include "cmd.h"
#include "util.h"
#include "csv.h"
#include "oauth.h"
#include "spotify.h"
#include "serve.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* CSV column order produced by `export`. */
static const char *const HEADER[] =
    { "Track", "Artist", "Album", "Time", "Genre", "Year", "URI" };
#define NCOL 7

/* ------------------------------------------------------------------ *
 * Small option parser
 * ------------------------------------------------------------------ */

/* Return the value following --name in argv, or NULL. Sets *found. */
static const char *opt_val(int argc, char **argv, const char *name, int *found)
{
    if (found) *found = 0;
    for (int i = 0; i < argc; i++) {
        if (!strcmp(argv[i], name)) {
            if (found) *found = 1;
            return (i + 1 < argc) ? argv[i + 1] : NULL;
        }
    }
    return NULL;
}

static int opt_flag(int argc, char **argv, const char *name)
{
    for (int i = 0; i < argc; i++)
        if (!strcmp(argv[i], name)) return 1;
    return 0;
}

/* Extract the bare track id from a "spotify:track:ID" URI (malloc'd). */
static char *uri_to_id(const char *uri)
{
    if (!uri) return NULL;
    const char *p = strrchr(uri, ':');
    if (!p) return NULL;
    return xstrdup(p + 1);
}

/* ------------------------------------------------------------------ *
 * export
 * ------------------------------------------------------------------ */

int cmd_export(int argc, char **argv)
{
    int have_out;
    const char *out = opt_val(argc, argv, "--output", &have_out);
    if (!have_out) out = opt_val(argc, argv, "-o", &have_out);
    if (!have_out || !out) {
        warnx_("export: missing --output FILE");
        return 2;
    }

    int do_serve = opt_flag(argc, argv, "--serve");
    int serve_port = 8000;
    const char *port_s = opt_val(argc, argv, "--port", NULL);
    if (port_s) {
        int p = atoi(port_s);
        if (p <= 0 || p > 65535) { warnx_("export: invalid --port %s", port_s); return 2; }
        serve_port = p;
    }

    char *token = oauth_access_token();
    if (!token) return 1;

    track_list list; track_list_init(&list);
    int rc = spotify_get_liked(token, &list);
    free(token);
    if (rc != 0) { track_list_free(&list); return 1; }

    strbuf csv; sb_init(&csv);
    csv_write_row(&csv, HEADER, NCOL);
    for (size_t i = 0; i < list.n; i++) {
        track *t = &list.items[i];
        char *dur = track_duration_str(t->duration_ms);
        char year[16]; snprintf(year, sizeof year, "%d", t->year);
        const char *row[NCOL] = {
            t->name ? t->name : "",
            t->artist ? t->artist : "",
            t->album ? t->album : "",
            dur,
            t->genre ? t->genre : "",
            t->year > 0 ? year : "",
            t->uri ? t->uri : ""
        };
        csv_write_row(&csv, row, NCOL);
        free(dur);
    }

    int w = write_file_mode(out, csv.data, csv.len, 0644);
    sb_free(&csv);
    track_list_free(&list);
    if (w != 0) {
        warnx_("export: cannot write %s", out);
        return 1;
    }
    printf("Exported %zu liked songs to %s\n", list.n, out);

    if (do_serve) {
        const char *base = strrchr(out, '/');
        base = base ? base + 1 : out;
        if (!base[0]) base = "export.csv";
        return serve_file(out, base, serve_port);
    }
    return 0;
}

/* ------------------------------------------------------------------ *
 * CSV import helpers (shared by playlist / unlike)
 * ------------------------------------------------------------------ */

/* Map a header cell to a column kind. */
enum col_kind { C_NONE, C_TRACK, C_ARTIST, C_ALBUM, C_GENRE, C_YEAR, C_URI, C_TIME };

static enum col_kind classify(const char *h)
{
    if (!strcasecmp(h, "track") || !strcasecmp(h, "name")) return C_TRACK;
    if (!strcasecmp(h, "artist") || !strcasecmp(h, "artists")) return C_ARTIST;
    if (!strcasecmp(h, "album")) return C_ALBUM;
    if (!strcasecmp(h, "genre") || !strcasecmp(h, "genres")) return C_GENRE;
    if (!strcasecmp(h, "year")) return C_YEAR;
    if (!strcasecmp(h, "uri")) return C_URI;
    if (!strcasecmp(h, "time") || !strcasecmp(h, "duration")) return C_TIME;
    return C_NONE;
}

/* Load tracks from a CSV file. Uses a header row to locate columns; if no
 * recognizable header, assumes the export column order. Returns 0 / fills
 * list, or -1 on read error. */
static int load_tracks_csv(const char *path, track_list *out)
{
    size_t len = 0;
    char *text = read_file(path, &len);
    if (!text) { warnx_("cannot read %s", path); return -1; }
    csv_table *t = csv_parse(text);
    free(text);
    if (t->n == 0) { csv_free(t); return 0; }

    enum col_kind kind[64];
    size_t ncols = t->rows[0].n < 64 ? t->rows[0].n : 64;
    int has_header = 0;
    for (size_t i = 0; i < ncols; i++) {
        kind[i] = classify(t->rows[0].fields[i]);
        if (kind[i] != C_NONE) has_header = 1;
    }

    size_t start = 0;
    if (has_header) {
        start = 1;
    } else {
        /* No header: fall back to the export column order. */
        static const enum col_kind dflt[NCOL] =
            { C_TRACK, C_ARTIST, C_ALBUM, C_TIME, C_GENRE, C_YEAR, C_URI };
        for (size_t i = 0; i < ncols && i < NCOL; i++) kind[i] = dflt[i];
        for (size_t i = NCOL; i < ncols; i++) kind[i] = C_NONE;
    }

    for (size_t r = start; r < t->n; r++) {
        csv_row *row = &t->rows[r];
        /* skip fully empty rows */
        int empty = 1;
        for (size_t c = 0; c < row->n; c++)
            if (row->fields[c][0]) { empty = 0; break; }
        if (empty) continue;

        track *tr = track_list_push(out);
        for (size_t c = 0; c < row->n && c < ncols; c++) {
            const char *val = row->fields[c];
            switch (kind[c]) {
                case C_TRACK:  tr->name = xstrdup(val); break;
                case C_ARTIST: tr->artist = xstrdup(val); break;
                case C_ALBUM:  tr->album = xstrdup(val); break;
                case C_GENRE:  tr->genre = xstrdup(val); break;
                case C_YEAR:   tr->year = atoi(val); break;
                case C_URI:    if (val[0]) { tr->uri = xstrdup(val); tr->id = uri_to_id(val); } break;
                default: break;
            }
        }
    }
    csv_free(t);
    return 0;
}

/* Ensure each track has a URI, searching by name+artist when absent.
 * Returns the number of tracks that still lack a URI (unresolved). */
static size_t resolve_uris(const char *token, track_list *list)
{
    size_t unresolved = 0;
    for (size_t i = 0; i < list->n; i++) {
        track *t = &list->items[i];
        if (t->uri && t->uri[0]) continue;
        if (!t->name || !t->name[0]) { unresolved++; continue; }
        char *uri = spotify_search_track(token, t->name, t->artist);
        if (uri) {
            t->uri = uri;
            t->id = uri_to_id(uri);
        } else {
            warnx_("could not resolve: %s — %s",
                   t->name, t->artist ? t->artist : "");
            unresolved++;
        }
    }
    return unresolved;
}

/* ------------------------------------------------------------------ *
 * playlist create
 * ------------------------------------------------------------------ */

int cmd_playlist(int argc, char **argv)
{
    if (argc < 1 || strcmp(argv[0], "create") != 0) {
        warnx_("usage: spotextractor playlist create --input FILE --name NAME [--public] [--description D] [--unlike]");
        return 2;
    }
    argc--; argv++; /* drop "create" */

    int hi, hn;
    const char *input = opt_val(argc, argv, "--input", &hi);
    if (!hi) input = opt_val(argc, argv, "-i", &hi);
    const char *name = opt_val(argc, argv, "--name", &hn);
    if (!hn) name = opt_val(argc, argv, "-n", &hn);
    const char *desc = opt_val(argc, argv, "--description", NULL);
    int is_public = opt_flag(argc, argv, "--public");
    int do_unlike = opt_flag(argc, argv, "--unlike");

    if (!hi || !input) { warnx_("playlist create: missing --input FILE"); return 2; }
    if (!hn || !name)  { warnx_("playlist create: missing --name NAME"); return 2; }

    track_list list; track_list_init(&list);
    if (load_tracks_csv(input, &list) != 0) { track_list_free(&list); return 1; }
    if (list.n == 0) { warnx_("no tracks found in %s", input); track_list_free(&list); return 1; }

    char *token = oauth_access_token();
    if (!token) { track_list_free(&list); return 1; }

    size_t missing = resolve_uris(token, &list);
    if (missing) warnx_("%zu track(s) could not be resolved and will be skipped", missing);

    /* Collect resolved URIs. */
    const char **uris = xmalloc(list.n * sizeof(char *));
    size_t nuri = 0;
    for (size_t i = 0; i < list.n; i++)
        if (list.items[i].uri && list.items[i].uri[0])
            uris[nuri++] = list.items[i].uri;
    if (nuri == 0) {
        warnx_("no resolvable tracks; nothing to add");
        free(uris); free(token); track_list_free(&list); return 1;
    }

    char *user = spotify_me_id(token);
    if (!user) { free(uris); free(token); track_list_free(&list); return 1; }

    char *pid = spotify_create_playlist(token, user, name, is_public, desc);
    free(user);
    if (!pid) { free(uris); free(token); track_list_free(&list); return 1; }

    int rc = spotify_playlist_add(token, pid, uris, nuri);
    if (rc == 0)
        printf("Created playlist '%s' with %zu track(s).\n", name, nuri);

    if (rc == 0 && do_unlike) {
        const char **ids = xmalloc(list.n * sizeof(char *));
        size_t nid = 0;
        for (size_t i = 0; i < list.n; i++)
            if (list.items[i].id && list.items[i].id[0])
                ids[nid++] = list.items[i].id;
        if (nid && spotify_remove_liked(token, ids, nid) == 0)
            printf("Removed %zu track(s) from Liked Songs.\n", nid);
        free(ids);
    }

    free(pid);
    free(uris);
    free(token);
    track_list_free(&list);
    return rc == 0 ? 0 : 1;
}

/* ------------------------------------------------------------------ *
 * unlike
 * ------------------------------------------------------------------ */

int cmd_unlike(int argc, char **argv)
{
    int hi;
    const char *input = opt_val(argc, argv, "--input", &hi);
    if (!hi) input = opt_val(argc, argv, "-i", &hi);
    if (!hi || !input) { warnx_("unlike: missing --input FILE"); return 2; }

    track_list list; track_list_init(&list);
    if (load_tracks_csv(input, &list) != 0) { track_list_free(&list); return 1; }
    if (list.n == 0) { warnx_("no tracks found in %s", input); track_list_free(&list); return 1; }

    char *token = oauth_access_token();
    if (!token) { track_list_free(&list); return 1; }

    resolve_uris(token, &list);

    const char **ids = xmalloc(list.n * sizeof(char *));
    size_t nid = 0;
    for (size_t i = 0; i < list.n; i++)
        if (list.items[i].id && list.items[i].id[0])
            ids[nid++] = list.items[i].id;

    int rc = 1;
    if (nid == 0) {
        warnx_("no resolvable track ids; nothing to remove");
    } else if (spotify_remove_liked(token, ids, nid) == 0) {
        printf("Removed %zu track(s) from Liked Songs.\n", nid);
        rc = 0;
    }

    free(ids);
    free(token);
    track_list_free(&list);
    return rc;
}
