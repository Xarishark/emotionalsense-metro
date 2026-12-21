/* The contract between the shell (shell/) and a game built as a library (METRO_SHELL_LIB): the shell owns the window, the game owns
 * everything else and is unloaded when it returns. */
#pragma once

/* The one symbol a game library exports. On Windows, one dllexport also stops the linker from exporting every other symbol (the generated code has far more
 * than the 65535 a DLL can hold). */
#ifdef _WIN32
#  define METRO_EXPORT __declspec(dllexport)
#else
#  define METRO_EXPORT
#endif

typedef struct {
    void *window;           /* SDL_Window*, made by the shell with SDL_WINDOW_VULKAN; the game never destroys it */
    int   title_hold;       /* > 0: return METRO_RUN_TITLE this many vblanks after the title scene appears (for tests) */
    double start_s;         /* out: CLOCK_MONOTONIC seconds when metro_game_run started */
    double title_s;         /* out: ... when the title scene first appeared (0: never) */
    int   skip_opening;     /* 1: press START until the title scene shows (a game reached by a switch) */
    int   switch_enabled;   /* 1: L/R on the title ask for the other game (needs both editions and both saves) */
    int   link_from;        /* > 0: run the Black Square up to its Link Disc title; 1 asked from the Clazziquai, 2 from the Black Square */
    unsigned long long video_frames;   /* out: movie frames drawn during the run (the opening, if it was not skipped) */
    double stop_s;          /* out: ... when the game decided to end (the shutdown starts) */
    int   pad_style;        /* in/out: the automatic button style + 1 (0 unknown), kept across games: each library starts without a pad seen */
} metro_shell_api;

/* What metro_game_run returns (besides the launcher codes METRO_EXIT_* of dialog.h, passed through). */
#define METRO_RUN_QUIT    0     /* the window was closed */
#define METRO_RUN_FRAMES  10    /* --frames was reached */
#define METRO_RUN_TITLE   11    /* title_hold vblanks after the title appeared */
#define METRO_RUN_SWITCH_CE 12  /* L on the title: the Clazziquai Edition */
#define METRO_RUN_SWITCH_BS 13  /* R on the title: the Black Square */
#define METRO_RUN_SWITCH_LINK 15 /* Link Disc picked in a title menu: the Black Square in Link Disc mode */
#define METRO_RUN_RESTART 14    /* "Restart the game" in the options: the shell runs this edition again */
#define METRO_RUN_FAILED  -1

typedef int (*metro_game_run_fn)(metro_shell_api *shell, int argc, char **argv);
