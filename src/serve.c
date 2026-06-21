#include "serve.h"
#include "util.h"

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <netinet/in.h>
#include <sys/socket.h>

/* Write all `len` bytes to fd, tolerating short writes / EINTR. Returns 0 on
 * success, -1 if the peer went away (EPIPE/ECONNRESET) or another error. */
static int send_all(int fd, const void *buf, size_t len)
{
    const char *p = buf;
    size_t left = len;
    while (left > 0) {
        ssize_t w = write(fd, p, left);
        if (w < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        p += w;
        left -= (size_t)w;
    }
    return 0;
}

/* Parse the request target path from the first request line in `buf`. Writes
 * a NUL-terminated copy into `out` (size `outsz`). Returns 0 on success. */
static int parse_target(const char *buf, char *out, size_t outsz)
{
    if (strncmp(buf, "GET ", 4) != 0) return -1;
    const char *start = buf + 4;
    const char *end = start;
    while (*end && *end != ' ' && *end != '\r' && *end != '\n') end++;
    size_t n = (size_t)(end - start);
    if (n == 0 || n >= outsz) return -1;
    memcpy(out, start, n);
    out[n] = '\0';
    return 0;
}

int serve_file(const char *path, const char *download_name, int port)
{
    size_t flen = 0;
    char *content = read_file(path, &flen);
    if (!content) {
        warnx_("serve: cannot read %s: %s", path, strerror(errno));
        return 1;
    }

    /* A broken client connection must not terminate the server. */
    signal(SIGPIPE, SIG_IGN);

    int srv = socket(AF_INET, SOCK_STREAM, 0);
    if (srv < 0) { warnx_("serve: socket: %s", strerror(errno)); free(content); return 1; }
    int one = 1;
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);

    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_port = htons((uint16_t)port);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(srv, (struct sockaddr *)&addr, sizeof addr) != 0) {
        warnx_("serve: cannot bind 127.0.0.1:%d: %s", port, strerror(errno));
        close(srv); free(content); return 1;
    }
    if (listen(srv, 8) != 0) {
        warnx_("serve: listen: %s", strerror(errno));
        close(srv); free(content); return 1;
    }

    printf("Serving %s at:\n\n  http://127.0.0.1:%d/%s\n\n",
           path, port, download_name);
    printf("Open that URL to download. Press Ctrl-C to stop.\n");
    fflush(stdout);

    /* Pre-build the response header (body length is fixed). */
    strbuf hdr; sb_init(&hdr);
    sb_appendf(&hdr,
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: text/csv; charset=utf-8\r\n"
        "Content-Disposition: attachment; filename=\"%s\"\r\n"
        "Content-Length: %zu\r\n"
        "Connection: close\r\n\r\n",
        download_name, flen);

    static const char *NOT_FOUND =
        "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";

    for (;;) {
        int cli = accept(srv, NULL, NULL);
        if (cli < 0) { if (errno == EINTR) continue; break; }

        char buf[2048];
        size_t n = 0;
        while (n < sizeof buf - 1) {
            ssize_t r = read(cli, buf, sizeof buf - 1 - n);
            if (r <= 0) break;
            n += (size_t)r;
            if (memmem(buf, n, "\r\n", 2)) break;
        }
        buf[n] = '\0';

        char target[1024];
        int is_favicon = 0;
        if (parse_target(buf, target, sizeof target) == 0)
            is_favicon = (strncmp(target, "/favicon", 8) == 0);

        if (is_favicon) {
            send_all(cli, NOT_FOUND, strlen(NOT_FOUND));
        } else {
            if (send_all(cli, hdr.data, hdr.len) == 0)
                send_all(cli, content, flen);
        }
        close(cli);
    }

    sb_free(&hdr);
    close(srv);
    free(content);
    return 0;
}
