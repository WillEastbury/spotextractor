# spotextractor

A command-line tool for managing your Spotify **Liked Songs** library.

`spotextractor` lets you export your liked songs to a file, build and upload
playlists from a file, and clean up your library by removing tracks from
Liked Songs once they have been moved into a playlist.

## Features

- **Export liked songs** — pull all of your Spotify Liked Songs to a file with
  the following fields per track:
  - Track
  - Artist
  - Album
  - Time (track duration)
  - Genre
  - Year
- **Create & upload a playlist** — take a file of tracks and create a new
  playlist (or upload to an existing one) on your Spotify account.
- **Unlike tracks** — remove the playlisted or selected tracks from your
  Liked Songs, so your library stays tidy after organising tracks into
  playlists.

## Requirements

- A Spotify account.
- A registered Spotify application (Client ID / Client Secret) with a redirect
  URI configured, used for OAuth authentication.

## Installation

> Installation instructions will be added once the toolchain is finalised.

## Authentication

`spotextractor` authenticates against the Spotify Web API using OAuth. You will
need to provide your application credentials (Client ID, Client Secret, and
redirect URI) via environment variables or a configuration file.

The following Spotify scopes are required:

- `user-library-read` — read your Liked Songs.
- `user-library-modify` — remove tracks from your Liked Songs.
- `playlist-modify-private` / `playlist-modify-public` — create and upload
  playlists.

## Usage

> Command reference will be expanded as the CLI is implemented.

### Export liked songs

Export all liked songs to a file:

```
spotextractor export --output liked-songs.csv
```

### Create / upload a playlist

Create a playlist from a file of tracks:

```
spotextractor playlist create --input liked-songs.csv --name "My Playlist"
```

### Unlike tracks

Remove the tracks listed in a file (or an uploaded playlist) from your
Liked Songs:

```
spotextractor unlike --input liked-songs.csv
```

## File format

Exported and imported files contain one track per row with the columns:

| Track | Artist | Album | Time | Genre | Year |
|-------|--------|-------|------|-------|------|

## License

To be determined.
