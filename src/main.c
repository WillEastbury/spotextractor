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
"  spotextractor auth login --manual     Headless auth (print URL, paste back)\n"
"  spotextractor auth complete URL       Finish a --manual login\n"
"  spotextractor auth status             Show current auth status\n"
"  spotextractor auth logout             Forget stored tokens\n"
"  spotextractor export --output FILE    Export Liked Songs to a CSV file\n"
"                        [--serve] [--port N]   Also serve it for download\n"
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
            int manual = 0;
            for (int i = 3; i < argc; i++)
                if (!strcmp(argv[i], "--manual") || !strcmp(argv[i], "--no-browser"))
                    manual = 1;
            int rc = manual ? oauth_login_manual(&cfg) : oauth_login(&cfg);
            config_free(&cfg);
            return rc;
        }
        if (!strcmp(sub, "complete")) {
            if (argc < 4) {
                warnx_("usage: spotextractor auth complete \"<redirect URL or code>\"");
                return 2;
            }
            return oauth_complete(argv[3]);
        }
        if (!strcmp(sub, "status")) return oauth_status();
        if (!strcmp(sub, "logout")) return oauth_logout();
        warnx_("unknown auth subcommand '%s' (use login|complete|status|logout)", sub);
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
