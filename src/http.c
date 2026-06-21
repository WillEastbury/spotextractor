#include "http.h"
#include "util.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>

/* Create a temp file (0600) and return its path (malloc'd). The fd is
 * closed; caller writes via path. die()s on failure. */
static char *make_temp(int *fd_out)
{
    const char *tmp = getenv("TMPDIR");
    if (!tmp || !tmp[0]) tmp = "/tmp";
    char *tpl = path_join(tmp, "spotextractor-XXXXXX");
    int fd = mkstemp(tpl);
    if (fd < 0) die("mkstemp(%s): %s", tpl, strerror(errno));
    /* mkstemp already creates with 0600 on Linux. */
    if (fd_out) *fd_out = fd; else close(fd);
    return tpl;
}

/* Write a `key = "value"` line to a curl config file. Values MUST be quoted:
 * curl mis-parses unquoted values that contain a colon (e.g. it silently
 * drops a `Content-Type: ...` header). Inside quotes curl processes \\ and \"
 * escapes, so those two characters are escaped here. URL/header/token values
 * never contain newlines, so this is injection-safe. */
static void cfg_line(strbuf *sb, const char *key, const char *val)
{
    sb_append(sb, key);
    sb_append(sb, " = \"");
    for (const char *p = val; *p; p++) {
        if (*p == '"' || *p == '\\') sb_putc(sb, '\\');
        sb_putc(sb, *p);
    }
    sb_append(sb, "\"\n");
}

int http_do(const http_request *req, http_response *resp)
{
    resp->status = 0;
    resp->body = NULL;
    resp->body_len = 0;

    /* Build the curl config file holding url, method, headers, token. */
    strbuf cfg; sb_init(&cfg);
    cfg_line(&cfg, "url", req->url);
    cfg_line(&cfg, "request", req->method ? req->method : "GET");
    if (req->bearer) {
        strbuf h; sb_init(&h);
        sb_appendf(&h, "Authorization: Bearer %s", req->bearer);
        cfg_line(&cfg, "header", h.data);
        sb_free(&h);
    }
    if (req->content_type) {
        strbuf h; sb_init(&h);
        sb_appendf(&h, "Content-Type: %s", req->content_type);
        cfg_line(&cfg, "header", h.data);
        sb_free(&h);
    }
    if (req->headers) {
        for (size_t i = 0; req->headers[i]; i++)
            cfg_line(&cfg, "header", req->headers[i]);
    }

    /* Optional request body -> its own temp file referenced as @file. */
    char *body_path = NULL;
    if (req->body && req->body_len > 0) {
        int bfd;
        body_path = make_temp(&bfd);
        const char *p = req->body;
        size_t left = req->body_len;
        while (left > 0) {
            ssize_t w = write(bfd, p, left);
            if (w < 0) { if (errno == EINTR) continue; close(bfd); die("write body temp: %s", strerror(errno)); }
            p += w; left -= (size_t)w;
        }
        close(bfd);
        strbuf ref; sb_init(&ref);
        sb_appendf(&ref, "@%s", body_path);
        cfg_line(&cfg, "data-binary", ref.data);
        sb_free(&ref);
    }

    int cfd;
    char *cfg_path = make_temp(&cfd);
    if (write(cfd, cfg.data, cfg.len) != (ssize_t)cfg.len)
        die("write curl config: %s", strerror(errno));
    close(cfd);
    sb_free(&cfg);

    /* Response body goes to a temp file; status code comes back on stdout. */
    char *resp_path = make_temp(NULL);

    int pipefd[2];
    if (pipe(pipefd) != 0) die("pipe: %s", strerror(errno));

    pid_t pid = fork();
    if (pid < 0) die("fork: %s", strerror(errno));

    if (pid == 0) {
        /* child */
        close(pipefd[0]);
        if (dup2(pipefd[1], STDOUT_FILENO) < 0) _exit(127);
        close(pipefd[1]);
        char *const argv[] = {
            (char *)"curl",
            (char *)"-sS",                 /* silent but show errors */
            (char *)"--max-time", (char *)"60",
            (char *)"--retry", (char *)"2",
            (char *)"-o", resp_path,       /* body -> file            */
            (char *)"-w", (char *)"%{http_code}", /* status -> stdout */
            (char *)"-K", cfg_path,
            NULL
        };
        execvp("curl", argv);
        _exit(127);                        /* curl not found */
    }

    /* parent */
    close(pipefd[1]);
    strbuf code; sb_init(&code);
    char buf[64];
    ssize_t r;
    while ((r = read(pipefd[0], buf, sizeof buf)) > 0)
        sb_append_len(&code, buf, (size_t)r);
    close(pipefd[0]);

    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}

    int rc = 0;
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        if (WIFEXITED(status) && WEXITSTATUS(status) == 127)
            warnx_("failed to execute 'curl' — is it installed and on PATH?");
        else
            warnx_("curl failed (exit %d) for %s",
                   WIFEXITED(status) ? WEXITSTATUS(status) : -1, req->url);
        rc = -1;
    } else {
        resp->status = strtol(code.data, NULL, 10);
        size_t blen = 0;
        char *body = read_file(resp_path, &blen);
        if (!body) { body = xstrdup(""); blen = 0; }
        resp->body = body;
        resp->body_len = blen;
    }

    sb_free(&code);
    unlink(cfg_path);
    unlink(resp_path);
    if (body_path) { unlink(body_path); free(body_path); }
    free(cfg_path);
    free(resp_path);
    return rc;
}

void http_response_free(http_response *resp)
{
    if (!resp) return;
    free(resp->body);
    resp->body = NULL;
    resp->body_len = 0;
}
