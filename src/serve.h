#ifndef SPOTEXTRACTOR_SERVE_H
#define SPOTEXTRACTOR_SERVE_H

/* Serve a single file over HTTP on 127.0.0.1:port for download (sends it
 * with Content-Disposition: attachment using `download_name`). Loops until
 * interrupted (Ctrl-C). Returns 0 on clean shutdown, non-zero on setup
 * error (e.g. cannot bind the port). */
int serve_file(const char *path, const char *download_name, int port);

#endif
