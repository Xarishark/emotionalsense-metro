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
/* 1 when on the title screen proper (with no host dialog open); request opening the options dialog from UI/touch */
int metro_dialog_on_title(void);
int metro_dialog_active(void);
int metro_dialog_touch_haptics(void);
void metro_dialog_request_options(void);

/* The shell (shell/, round 37): on the title screen L asks for the Clazziquai Edition and R for the Black Square, when the shell turned it on
 * (both editions prepared, both saves there). metro_switch_request() is 0 (none), or the METRO_SWITCH_* asked; the host loop then returns. */
extern int metro_switch_enabled;
#define METRO_SWITCH_CE 1
#define METRO_SWITCH_BS 2
#define METRO_SWITCH_LINK 4      /* L held and R: the Link Disc */
extern int metro_link_from;      /* shell_api.link_from of this run */
#define METRO_SWITCH_RESTART 3   /* "Restart the game" inside the shell: the shell loads this edition again (same window) */
extern int metro_shell_mode;   /* 1: running as a library under the shell */
int metro_switch_request(void);
/* The shell asks for the opening to be skipped: START is pulsed until the title scene shows, with a deadline (about 15 s of vblanks). */
extern int metro_skip_opening;
int metro_skip_active(void);   /* skipping and the title not yet shown: the frame is black and the movie sound off */
extern unsigned long long metro_mpeg_frames;

#define METRO_EXIT_OPEN_LAUNCHER 75     /* = launcher/metro_config.py GAME_EXIT_OPEN_LAUNCHER */
#define METRO_EXIT_RESTART       76     /* = launcher/metro_config.py GAME_EXIT_RESTART */
#define METRO_EXIT_UPDATE        77     /* = launcher/metro_config.py GAME_EXIT_UPDATE */

#endif
