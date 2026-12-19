# Link Disc (Black Square + Clazziquai Edition)

The original game's mode that plays the Clazziquai songs with the Black Square engine (the only place with 6B FX for them).
Both discs have to be prepared. Measured in Round 75 (19/12/2026).

## The original flow
Black Square title -> Link Disc (two LEFTs from Club Tour) -> START -> "insert DJMAX PORTABLE" YES -> choose Clazziquai ->
"insert Clazziquai" YES -> the game installs `ms0:PSP/SAVEDATA/ULKS46189LINK/DATA01..61.TPK` (copies of its disc's
`linkdata/`) -> "Change UMD" -> Link Disc title ("Clazziquai Edition"). Later visits skip the install.

## What the host does
- `game/linkdisc.c`: when the screen that waits for the Clazziquai UMD asks `sceUmdGetDriveStat` (BS `0x000CBC74`), it answers
  "no disc" once, then points `disc0:` at the Clazziquai disc (`<data>/../../disc`). The Son of Sun add-on is suspended first:
  its virtual `data.tpa` belongs to the Black Square disc.
- Emulation fixes the flow needed: the "Memory Stick inserted" callback fires on registration, callbacks get their `common`
  argument in `a2`, an open with CREAT and no TRUNC keeps the file, and an empty save from the utility makes the folder.

## The shortcut (Linux PC and Steam Deck: the two games under the shell)
Under the `[R1]` switch hint, both titles say "Hold [L1] and press [R1] to Link Disc" (the button symbols follow `--buttons`). The shell loads the Black Square from a fresh
boot with `link_from` set, and `metro_linkdisc_drive` presses the game's own menus under a black "Link Disc..." screen up to the Link
Disc title: LEFT until the carousel is on Link Disc, START, the two disc prompts, the Clazziquai choice.
The Link Disc entry of both title menus does the same as L1+R1. Every step checks the scene word; a screen
it does not expect, or a step that takes too long, ends the driving and shows what the game shows.

On the Link Disc title, Cancel goes back to the game the shortcut was pressed in. Windows and Android have no game switch: there the
mode is reached by the game's own Link Disc menu.

## Limits
- Choosing "DJMAX PORTABLE 1 or 2" leaves the game waiting for a disc the recomp does not have.
- Going back to the Black Square's own disc inside the same run is not handled (restart the game).

Route: `bs_link_disc`.
