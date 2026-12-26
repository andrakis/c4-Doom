// dg-keys.c -- a browser keyCode as Doom names the key (doomkeys.h), 0 for
// one it has no use for: the keys of libjs's display and of a C4IX window
// (dg-gui.c), and of a terminal (dg-term.c, through c4's termin). Ctrl
// fires, Space opens, Alt strafes and Shift runs, as the original's
// defaults have it.

#include "doomkeys.h"

int dg_dkey(int code) {
    if (code >= 65 && code <= 90) return code + 32;     // letters, lower case
    if (code >= 48 && code <= 57) return code;          // digits
    if (code >= 112 && code <= 121) return 0x80 + 0x3b + (code - 112);   // F1-F10
    switch (code) {
    case 122: return KEY_F11;
    case 123: return KEY_F12;
    case 37: return KEY_LEFTARROW;
    case 38: return KEY_UPARROW;
    case 39: return KEY_RIGHTARROW;
    case 40: return KEY_DOWNARROW;
    case 13: return KEY_ENTER;
    case 27: return KEY_ESCAPE;
    case 9: return KEY_TAB;
    case 8: return KEY_BACKSPACE;
    case 17: return KEY_FIRE;
    case 32: return KEY_USE;
    case 16: return KEY_RSHIFT;
    case 18: return KEY_RALT;
    case 19: return KEY_PAUSE;
    case 61: case 187: return KEY_EQUALS;
    case 173: case 189: return KEY_MINUS;
    case 188: return ',';
    case 190: return '.';
    case 191: return '/';
    case 186: return ';';
    case 222: return '\'';
    case 219: return '[';
    case 221: return ']';
    case 220: return '\\';
    case 192: return '`';
    case 36: return KEY_HOME;
    case 35: return KEY_END;
    case 33: return KEY_PGUP;
    case 34: return KEY_PGDN;
    case 45: return KEY_INS;
    case 46: return KEY_DEL;
    }
    return 0;
}
