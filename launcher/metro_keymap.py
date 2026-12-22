"""Keyboard map: the key of each PSP action, as launcher.json's `keymap`, which the game reads at start and its options dialog
writes (ported from the Portable 3's es_keymap.py).

The text is "cross=z,circle=x": only what differs from the default, key names as SDL names them for the player's layout
(`SDL_GetKeyName`: "z", "Return", "Left", "Left Shift"), the same rules as psprecomp/src/window.c. Escape, F9, F11 and
F12 are reserved; a key another action holds swaps places; only the triggers may have no key."""
from typing import Dict, Optional

ACTIONS = ("up", "down", "left", "right", "cross", "circle", "square", "triangle", "l", "r",
           "start", "select", "stick_left", "stick_right", "trigger_left", "trigger_right")
DEFAULTS = {"up": "Up", "down": "Down", "left": "Left", "right": "Right", "cross": "z", "circle": "x",
            "square": "a", "triangle": "s", "l": "q", "r": "w", "start": "Return", "select": "Backspace",
            "stick_left": "e", "stick_right": "r", "trigger_left": "none", "trigger_right": "none"}
RESERVED = ("escape", "f9", "f11", "f12")
PRESSED, OK, RESERVED_KEY, UNKNOWN = "pressed", "ok", "reserved", "unknown"

# Tk keysym -> SDL key name, for what a character does not say
TK_TO_SDL = {
    "Return": "Return", "KP_Enter": "Keypad Enter", "space": "Space", "BackSpace": "Backspace", "Tab": "Tab",
    "ISO_Left_Tab": "Tab", "Left": "Left", "Right": "Right", "Up": "Up", "Down": "Down", "Delete": "Delete",
    "Insert": "Insert", "Home": "Home", "End": "End", "Prior": "PageUp", "Next": "PageDown",
    "Shift_L": "Left Shift", "Shift_R": "Right Shift", "Control_L": "Left Ctrl", "Control_R": "Right Ctrl",
    "Alt_L": "Left Alt", "Alt_R": "Right Alt", "Caps_Lock": "CapsLock", "Escape": "Escape",
    "KP_Add": "Keypad +", "KP_Subtract": "Keypad -", "KP_Multiply": "Keypad *", "KP_Divide": "Keypad /",
    "KP_Decimal": "Keypad .", "KP_Separator": "Keypad .",
    "dead_acute": "'", "dead_grave": "`",       # US-International: SDL names the key, Tk the accent
}
TK_TO_SDL.update({"F%d" % i: "F%d" % i for i in range(1, 13)})
TK_TO_SDL.update({"KP_%d" % i: "Keypad %d" % i for i in range(10)})


def from_tk(keysym: str, char: str = "") -> Optional[str]:
    """The SDL name of the key Tk reports (event.keysym, event.char), None when it has none we know."""
    if keysym in TK_TO_SDL:
        return TK_TO_SDL[keysym]
    if len(keysym) == 1:                        # letters and digits: the layout's own character
        return keysym.lower()
    if len(char) == 1 and char.isprintable() and not char.isspace():
        return char.lower()
    return None


def canon(name: str) -> str:
    """One spelling per key: a single character is lower case, 'none' is 'none'."""
    name = name.strip()
    if len(name) == 1:
        return name.lower()
    return "none" if name.lower() == "none" else name


def parse(spec: str) -> Dict[str, str]:
    """The text to a full map (default plus the pairs that are valid); pairs the game would refuse are dropped."""
    m = dict(DEFAULTS)
    for pair in (spec or "").split(","):
        act, _, key = pair.partition("=")
        if act.strip() in m:
            set_key(m, act.strip(), key)
    return m


def serialize(m: Dict[str, str]) -> str:
    """Only what differs from the default."""
    return ",".join("%s=%s" % (a, m[a]) for a in ACTIONS if m.get(a, DEFAULTS[a]) != DEFAULTS[a])


def set_key(m: Dict[str, str], action: str, key: str) -> str:
    """Give `action` the key. A key held by another action swaps with it. Returns OK, RESERVED_KEY or UNKNOWN."""
    key = canon(key)
    if action not in DEFAULTS or not key or "," in key:
        return UNKNOWN
    if key.lower() in RESERVED:
        return RESERVED_KEY
    if key == "none" and action not in ("trigger_left", "trigger_right"):
        return UNKNOWN
    if key != "none":
        for other in ACTIONS:
            if other != action and m[other].lower() == key.lower():
                m[other] = m[action]
    m[action] = key
    return OK


def normalize(spec: str) -> str:
    """What the file keeps: valid pairs only, in the canonical order."""
    return serialize(parse(spec))
