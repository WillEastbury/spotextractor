#include <stdio.h>
#include <string.h>

#include "util.h"
#include "config.h"
#include "oauth.h"
#include "cmd.h"

static const char *USAGE =
"spotextractor — manage your Spotify Liked Songs (pure C, curl for TLS)\n"
"\n"
"Usage:\n"
"  spotextractor auth login              Authorize with Spotify (PKCE)\n"
"  spotextractor auth status             Show current auth status\n"
"  spotextractor auth logout             Forget stored tokens\n"
"  spotextractor export --output FILE    Export Liked Songs to a CSV file\n"
"  spotextractor playlist create --input FILE --name NAME [--public]\n"
"                                        [--description D] [--unlike]\n"
"  spotextractor unlike --input FILE     Remove listed tracks from Liked Songs\n"
"\n"
"Fields per track: Track, Artist, Album, Time, Genre, Year.\n";

int main(int argc, char **argv)
{
    if (argc < 2) {
        fputs(USAGE, stdout);
        return argc < 2 ? 1 : 0;
    }
    if (!strcmp(argv[1], "-h") || !strcmp(argv[1], "--help") ||
        !strcmp(argv[1], "help")) {
        fputs(USAGE, stdout);
        return 0;
    }

    if (!strcmp(argv[1], "auth")) {
        const char *sub = argc > 2 ? argv[2] : "status";
        if (!strcmp(sub, "login")) {
            app_config cfg = config_load();
            int rc = oauth_login(&cfg);
            config_free(&cfg);
            return rc;
        }
        if (!strcmp(sub, "status")) return oauth_status();
        if (!strcmp(sub, "logout")) return oauth_logout();
        warnx_("unknown auth subcommand '%s' (use login|status|logout)", sub);
        return 2;
    }

    if (!strcmp(argv[1], "export"))
        return cmd_export(argc - 2, argv + 2);
    if (!strcmp(argv[1], "playlist"))
        return cmd_playlist(argc - 2, argv + 2);
    if (!strcmp(argv[1], "unlike"))
        return cmd_unlike(argc - 2, argv + 2);

    warnx_("command '%s' is not implemented yet", argv[1]);
    return 2;
}
