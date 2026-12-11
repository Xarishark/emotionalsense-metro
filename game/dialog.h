/* dialog.h -- the host's dialogs on the title screen (Round 23, docs/options-dialog.md): cancel / Esc asks "Quit the game?",
 * SELECT opens the options of the recomp. Drawn by the host over the frame in the look of the game's own box; texts are Noto Sans. */
#ifndef METRO_DIALOG_H
#define METRO_DIALOG_H

#include <stdint.h>

/* registers the pad filter and the overlay; `root` is the data folder (launcher.json lives there) */
void metro_dialog_init(const char *root);
/* what the host started with for an option of the dialog ("speed", "buttons", ...): the first thing the dialog shows */
void metro_dialog_seed(const char *key, const char *val);
/* the process exit code the host leaves with: 0, or the launcher's "open me" / "restart" codes (75 / 76) */
int metro_dialog_exit_code(void);

#define METRO_EXIT_OPEN_LAUNCHER 75     /* = launcher/metro_config.py GAME_EXIT_OPEN_LAUNCHER */
#define METRO_EXIT_RESTART       76     /* = launcher/metro_config.py GAME_EXIT_RESTART */

#endif
