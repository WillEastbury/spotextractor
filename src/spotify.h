#ifndef SPOTEXTRACTOR_SPOTIFY_H
#define SPOTEXTRACTOR_SPOTIFY_H

#include <stddef.h>

/* A single track with the fields we export/import. */
typedef struct {
    char *uri;        /* spotify:track:...                       */
    char *id;         /* track id (the part after the last ':')  */
    char *name;
    char *artist;     /* primary artist name(s), joined by ", "  */
    char *artist_id;  /* primary artist id (for genre lookup)    */
    char *album;
    char *genre;      /* artist genre(s), joined by "; "         */
    int   duration_ms;
    int   year;
} track;

typedef struct {
    track  *items;
    size_t  n;
    size_t  cap;
} track_list;

void track_list_init(track_list *l);
void track_list_free(track_list *l);
track *track_list_push(track_list *l);   /* returns zeroed slot */

/* Format duration_ms as "m:ss" into a malloc'd string. */
char *track_duration_str(int duration_ms);

/* ------------------------------------------------------------------ *
 * Spotify Web API operations. `token` is an OAuth access token.
 * Functions return 0 / non-NULL on success.
 * ------------------------------------------------------------------ */

/* Fetch all Liked Songs (paginated) and resolve artist genres (batched). */
int spotify_get_liked(const char *token, track_list *out);

/* Current user's Spotify id (malloc'd) or NULL. */
char *spotify_me_id(const char *token);

/* Create a playlist; returns malloc'd playlist id or NULL. */
char *spotify_create_playlist(const char *token, const char *user_id,
                              const char *name, int is_public,
                              const char *description);

/* Add track URIs to a playlist (batched 100/request). Returns 0 on success. */
int spotify_playlist_add(const char *token, const char *playlist_id,
                         const char *const *uris, size_t n);

/* Remove track ids from Liked Songs (batched 50/request). Returns 0. */
int spotify_remove_liked(const char *token, const char *const *ids, size_t n);

/* Search a single track by name (+ optional artist); malloc'd URI or NULL. */
char *spotify_search_track(const char *token, const char *name,
                           const char *artist);

#endif
