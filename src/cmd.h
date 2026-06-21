#ifndef SPOTEXTRACTOR_CMD_H
#define SPOTEXTRACTOR_CMD_H

/* Sub-command entry points. argv/argc are the arguments *after* the
 * command word (e.g. for "export --output x", argv[0] == "--output"). */
int cmd_export(int argc, char **argv);
int cmd_playlist(int argc, char **argv);
int cmd_unlike(int argc, char **argv);

#endif
