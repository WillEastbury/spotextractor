# spotextractor

A command-line tool for managing your Spotify **Liked Songs** library.

`spotextractor` lets you export your liked songs to a file, build and upload
playlists from a file, and clean up your library by removing tracks from
Liked Songs once they have been moved into a playlist.

Written in **pure C with no library dependencies**. HTTPS/TLS is delegated to
the `curl` binary at runtime — the C code never speaks TLS itself, so there is
no bundled crypto stack to audit or keep patched.

## Features

- **Export liked songs** — pull all of your Spotify Liked Songs to a CSV file
  with one row per track:
  - Track, Artist, Album, Time (mm:ss), Genre, Year, and the Spotify URI.
- **Create & upload a playlist** — take a file of tracks and create a new
  playlist on your account, adding every track.
- **Unlike tracks** — remove the playlisted or selected tracks from your
  Liked Songs, so your library stays tidy after organising tracks into
  playlists. Available as a standalone command or as `--unlike` on
  `playlist create`.

## Requirements

- A C11 compiler (`gcc` or `clang`) and `make`.
- The `curl` binary on `PATH` (used for all HTTPS requests).
- A Spotify account and a registered Spotify application (for a Client ID).

## Build

```
make
```

This produces the `spotextractor` binary in the project root. Run `make clean`
to remove build artifacts.

## Spotify application setup

`spotextractor` authenticates using the **Authorization Code flow with PKCE**,
so it needs a Client ID but **no client secret** (nothing secret is stored on
disk except your OAuth tokens).

1. Go to the [Spotify Developer Dashboard](https://developer.spotify.com/dashboard)
   and create an app.
2. Copy the **Client ID**.
3. Add a **Redirect URI** of `http://127.0.0.1:8888/callback` (must match
   exactly; Spotify requires the loopback IP `127.0.0.1`, not `localhost`).

The OAuth scopes requested are:

- `user-library-read` — read your Liked Songs.
- `user-library-modify` — remove tracks from your Liked Songs.
- `playlist-modify-private` / `playlist-modify-public` — create and fill
  playlists.

## Configuration

Provide your Client ID (and optionally a custom redirect URI) via environment
variables:

```
export SPOTEXTRACTOR_CLIENT_ID=your_client_id
export SPOTEXTRACTOR_REDIRECT_URI=http://127.0.0.1:8888/callback   # optional
```

…or via a config file at `~/.config/spotextractor/config`:

```
client_id = your_client_id
redirect_uri = http://127.0.0.1:8888/callback
```

(`$XDG_CONFIG_HOME` is honoured if set.)

## Authentication

```
spotextractor auth login     # opens the consent URL, captures the redirect
spotextractor auth status    # show login state and token expiry
spotextractor auth logout    # forget stored tokens
```

`auth login` prints an authorization URL (and tries to open your browser),
then starts a tiny local server on `127.0.0.1` to capture the redirect. Tokens
are stored at `~/.config/spotextractor/token.json` with `0600` permissions and
are refreshed automatically when they expire.

## Usage

### Export liked songs

```
spotextractor export --output liked-songs.csv
```

Add `--serve` to also host the file on a loopback HTTP endpoint for download
(handy on headless or mobile setups, e.g. Termux):

```
spotextractor export --output liked-songs.csv --serve [--port 8000]
```

This prints a `http://127.0.0.1:<port>/liked-songs.csv` URL that serves the file
as a download (`Content-Disposition: attachment`). It binds to `127.0.0.1`
only and serves just that one file; press Ctrl-C to stop.

### Create / upload a playlist

```
spotextractor playlist create --input liked-songs.csv --name "My Playlist" \
    [--public] [--description "Songs I exported"] [--unlike]
```

- `--public` makes the playlist public (default: private).
- `--unlike` also removes the added tracks from your Liked Songs afterwards.

### Unlike tracks

```
spotextractor unlike --input liked-songs.csv
```

Removes every track listed in the file from your Liked Songs. Edit/trim the
exported CSV first to unlike only a selection.

## File format

A CSV with a header row:

| Track | Artist | Album | Time | Genre | Year | URI |
|-------|--------|-------|------|-------|------|-----|

- The **URI** column (`spotify:track:...`) is written on export and used for
  exact, fast matching on import.
- For hand-authored files without a URI, `spotextractor` falls back to
  searching Spotify by track name + artist.
- Column order is flexible when a header row is present; a header-less file is
  assumed to follow the export column order above.

## Security notes

- TLS is handled entirely by `curl`; no cryptographic transport is implemented
  in this codebase.
- The access token and request headers are passed to `curl` via a `0600`
  temporary config file (`curl -K`), never on the command line, so they do not
  appear in the process list.
- Auth uses PKCE (S256) with a CSRF `state` check on the redirect; no client
  secret is required or stored.
- Token storage is restricted to the owner (`0600`).

## License

To be determined.
