/* Crash and hang reports: <data>/crashes/crash-<UTC date-time>.txt.
 *
 * The report holds no arbitrary environment variables (only the game's own options),
 * no save data and no disc content, and the user's home folder is printed as "~".
 * Nothing is sent anywhere. */
#ifndef ES_CRASH_H
#define ES_CRASH_H

void es_crash_init(const char *data, int library);   /* library: running inside the shell (Windows then skips the stdout/stderr tee) */
void es_crash_tick(void);
void es_crash_flush(void);
void es_crash_shutdown(void);   /* shell: undo es_crash_init before the game library is unloaded */

#endif
