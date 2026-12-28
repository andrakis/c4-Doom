// dg-gui.c -- the port's platform on libjs's display (libjs/guest/gui.h):
// C4IX, where the desktop gives the display way until the game ends
// (dg-c4ix.c), and the bare machine and C4DOS (dg-bare.c).
//
// Doom's 320x200 frames go out 8-bit, as GUI_BLIT8 with their palette
// (dg-sum.c), and the host scales them to 640x480: 2x across and 2.4x
// down, the 4:3 shape a VGA monitor gave them. On C4IX, with -window or
// when a program that does not give way has the display, they go to the
// Terminal window the game was started from instead (dg-c4ix.c); with -term,
// or started as tdoom, as text in the terminal itself (dg-term.c). Keys come from the
// display's event ring, as Doom's own key codes (doomkeys.h): Ctrl fires,
// Space opens, Alt strafes and Shift runs, as the original's defaults
// have it. Time is the machine's (TIME); a sleep is a USLP, which on C4IX
// is a sleep of this task alone. A -timedemo runs without the display:
// its frames are checksummed, not shown -- unless -show is given too,
// so that the time it takes counts the drawing.

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <unistd.h>
#include <c4games.h>     // c4_gamedir: a user's saves in ~/.local/share/games (plan-nonroot NR9)
#include "doomgeneric.h"
#include "doomkeys.h"
#include "m_argv.h"
#include "gui.h"

int  dg_take(void);                     // the display is ours to use
void dg_give(void);                     // and given back
int  dg_win_open(void);                 // or a window (C4IX's; 0 elsewhere)
void dg_win_draw(unsigned char *pixels, int *pal);
int  dg_win_key(int *code, int *down);
void dg_win_close(void);
void dg_sound_init(void);               // dg-snd.c
int  dgt_wanted(void);                  // dg-term.c: a terminal (C4IX; dg-bare.c: none)
int  dgt_open(void);
void dgt_frame(unsigned char *pixels, int *pal);
int  dgt_key(int *pressed, unsigned char *key);

enum { W = 640, H = 480, RING = 65536, KQ = 64 };

static int on;                          // the display is ours
static int win;                         // or the game plays in a window
static int term;                        // or in a terminal (dg-term.c)
static int *ring;
static int kq[KQ];                      // keys waiting: (pressed << 8) | Doom's code
static int kh, kt;

static void dg_close(void) {
    if (!on) return;
    gui_cursor(GUI_PTR_ARROW);
    gui_detach();
    dg_give();
    on = 0;
}

static void dg_unwin(void) { dg_win_close(); }

static int dg_window(void) {
    if (!(win = dg_win_open())) return 0;
    atexit(dg_unwin);
    return 1;
}

void DG_Init() {
    int t;
    // -term, or started as tdoom: in the terminal (dg-term.c). doom alone is
    // the graphical game, over ssh too, where it says what plays here
    t = M_CheckParm("-term") || M_CheckParm("--term") || dgt_wanted();
    if (t) {
        if ((term = dgt_open())) return;
        printf("doom: -term: there is no terminal here\n");
        exit(1);
    }
    if (getenv("SSH_TTY")) printf("doom: playing on this machine's display; tdoom plays in this terminal\n");
    if (M_CheckParm("-timedemo") && !M_CheckParm("-show") && !M_CheckParm("--show")) return;
    if ((M_CheckParm("-window") || M_CheckParm("--window")) && dg_window()) return;
    if (!gui_present()) {
        printf("doom: this machine has no display (tdoom plays in a terminal)\n");
        return;
    }
    if (!dg_take()) {
        if (dg_window()) { printf("doom: a program has the display; playing in the window\n"); return; }
        printf("doom: a program has the display\n");
        return;
    }
    if (!(ring = (int *)malloc(RING)) || !gui_attach(ring, RING, W, H)) { dg_give(); return; }
    gui_events(GUI_M_KEYS | GUI_M_WINDOW);
    gui_cursor(GUI_PTR_NONE);
    gui_clear(0x000000);
    gui_show();
    on = 1;
    atexit(dg_close);
}

void DG_DrawFrame() {}

void DG_DrawFrame8(unsigned char *pixels, int *pal) {
    if (term) { dgt_frame(pixels, pal); return; }
    if (win) { dg_win_draw(pixels, pal); return; }
    if (!on) return;
    gui_blit8(0, 0, 320, 200, (char *)pixels, 320, pal, W, H);
    gui_show();
}

int dg_dkey(int code);                  // dg-keys.c

static void dg_queue(int code, int down) {
    int k;
    if (!(k = dg_dkey(code)) || (kt + 1) % KQ == kh) return;
    kq[kt] = (down ? 256 : 0) | k;
    kt = (kt + 1) % KQ;
}

int DG_GetKey(int *pressed, unsigned char *key) {
    int ev[4], k, code, down;
    if (term) return dgt_key(pressed, key);
    // the window closed: the game ends, as it does when it is quit
    while (win && (k = dg_win_key(&code, &down)) != 0) {
        if (k < 0) exit(0);
        dg_queue(code, down);
    }
    while (on && gui_poll(ev)) {
        if (ev[0] == GUI_EV_KEYDOWN || ev[0] == GUI_EV_KEYUP) dg_queue(ev[1], ev[0] == GUI_EV_KEYDOWN);
    }
    if (kh == kt) return 0;
    *pressed = kq[kh] >> 8;
    *key = kq[kh] & 255;
    kh = (kh + 1) % KQ;
    return 1;
}

void DG_SetWindowTitle(const char *title) { (void)title; }

uint32_t plat_ms(void) { return __time(); }
void plat_sleep(uint32_t ms) { if (ms) __c4_usleep(ms * 1000); }

// On C4IX the game lives in /usr/games/doom, where its config and saved
// games go too, as they did beside DOOM.EXE, and it starts there: the WAD
// there is a RAM file, which seeks, where the same name looked up from
// elsewhere can be the host's file of it, which does not. On the bare
// machine and under C4DOS there is only the one directory, and the chdir
// fails. Anyone but root keeps them in ~/.local/share/games/doom (c4_gamedir:
// the WAD linked from /usr/games/doom, so it is the same RAM file).
int main(int argc, char **argv) {
    chdir(c4_gamedir("doom"));
    doomgeneric_Create(argc, argv);
    for (;;) doomgeneric_Tick();
    return 0;
}
