// dg-term.c -- Doom in a terminal: `tdoom` (the same program under its own
// name in /usr/games/bin), or `doom -term` (helios
// ~/gate/plans/plan-termgame.md); `doom` alone is the graphical game, over
// ssh too. The frames go out
// through c4's termfb (games/common/termfb.c) as 256-colour half blocks, the
// cells that changed only -- or a console's 16 colours where that is what the
// terminal has (dgt_colours, below); the keys and the mouse come in through c4's
// termin (games/common/termin.c): exact where the terminal reports keys let
// go (the kitty keyboard protocol; Windows Terminal's win32-input-mode with
// -termw32), and guessed from auto-repeat where it does not.
//
// The terminal is put raw, onto its alternate screen, the cursor hidden and
// the mouse reported (any motion, SGR form, in pixels where it can), and is
// given all of that back at the end however the game ends: quit from the
// menu, Ctrl-C (a byte here, code 3 from termin), SIGTERM or SIGHUP (the ssh
// connection gone). A frame is drawn only when the terminal has room for it
// (select says writable), at most 35 a second (Doom's tics): a slow link
// costs frames, not lag. With no sound card to reach over ssh, -term plays
// without sound (-nosound). The view is the whole screen (screenblocks 11,
// put back before the config is saved) and the bottom row is a text HUD:
// health, armour, ammo, keys, the level and the frames a second.
//
//   -termsize COLSxROWS   at most this much of the terminal (160x50)
//   -termfps N            at most N frames a second (35)
//   -termpoint            one sample a pixel (termfb's TF_POINT)
//   -termw32              ask for win32-input-mode (Windows Terminal)
//   -termdebug FILE       each key and mouse event Doom is given, with its ms (tests)
//   -term16, -term256     the console's 16 colours, or 256, whatever TERM says
//   -termcp437            the blocks as CP437's bytes, not UTF-8 (a terminal that
//                         takes bytes as CP437; C4IX's console reads UTF-8 too)
//
// The colours: 256 where the terminal says so (TERM *256color*, *direct*,
// *kitty*, or COLORTERM set) and for the rest of xterm's kin (xterm, screen,
// tmux, rxvt, putty); 16 for a console: TERM linux, vt*, ansi, cons*, dumb or
// none, and c4ix when nothing answers the attributes question (DA1). C4IX's
// own text console (c4pc's vterm.h, a VGA's 80 x 25 cells: the PC's, a
// hypervisor guest's) says TERM c4ix and answers nothing; C4IX's desktop
// Terminal says c4ix too, but answers, and has 256 colours.
//
// C4IX's and the gcc build's platform (C4IX's libc and POSIX both have
// termios, select, TIOCGWINSZ and signals); the bare machine and C4DOS have
// no terminal, and dg-bare.c's dgt_open says so.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <termios.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include "doomgeneric.h"
#include "doomkeys.h"
#include "d_event.h"
#include "doomstat.h"
#include "d_items.h"
#include "i_system.h"
#include "r_main.h"
#include "m_argv.h"
#include "termfb.h"
#include "termin.h"

int dg_dkey(int code);                  // dg-keys.c
extern int mousebfire, mousebforward;   // m_controls.c
extern int screenblocks, detailLevel;   // m_menu.c

enum { KQ = 64, IB = 512 };

static struct termios saved;
static int raw_on, on, cols, rows, capc = 160, capr = 50, fpsms = 28, flags;
static int pix, lastx = 0 - 1, buttons;
static int da;                          // the terminal answered DA1 (ESC [ c)
static volatile int winch, quit;
static int kq[KQ], kh, kt;
static uint32_t last;
static unsigned char ib[IB];
static FILE *dbg;
static int blocks0 = 0 - 1, nframes, fps, fpsat;
static char hud[256];

static void out(char *s) {
    int n, k;
    n = strlen(s);
    while (n > 0 && (k = write(1, s, n)) > 0) { s += k; n -= k; }
}

static void onwinch(int s) { (void)s; winch = 1; }
static void onquit(int s) { (void)s; quit = 1; }

static void size(void) {
    struct winsize w;
    cols = 80; rows = 25;
    if (ioctl(1, TIOCGWINSZ, &w) == 0 && w.ws_col > 0 && w.ws_row > 0) { cols = w.ws_col; rows = w.ws_row; }
    if (cols > capc) cols = capc;
    if (rows > capr) rows = capr;
}

void dgt_close(void) {
    if (!on) return;
    on = 0;
    termfb_close();
    out("\033[<u\033[?9001l\033[?1016l\033[?1006l\033[?1003l\033[?1049l\033[0m\033[?25h");
    tcdrain(1);
    if (raw_on) tcsetattr(0, TCSANOW, &saved);
    raw_on = 0;
}

static void queue(int down, int k) {
    if (!k || (kt + 1) % KQ == kh) return;
    if (dbg) { fprintf(dbg, "%u key %d %s\n", (unsigned)plat_ms(), k, down ? "down" : "up"); fflush(dbg); }
    kq[kt] = (down ? 256 : 0) | k;
    kt = (kt + 1) % KQ;
}

static void post_mouse(int dx) {
    event_t ev;
    ev.type = ev_mouse;
    ev.data1 = buttons;
    ev.data2 = dx;
    ev.data3 = 0;                       // no walking by the mouse: it turns only
    if (dbg) { fprintf(dbg, "%u mouse %d %d\n", (unsigned)plat_ms(), buttons, dx); fflush(dbg); }
    D_PostEvent(&ev);
}

// a terminal's button (0 left, 1 middle, 2 right) as the bit of Doom's mouse
// buttons its binding wants: left fires, right walks forward
static int bit(int b) {
    if (b == 0) return 1 << mousebfire;
    if (b == 2) return 1 << mousebforward;
    return 0;
}

static void handle(struct ti_ev *e) {
    int k;
    if (e->type == TI_DA) { da = 1; return; }
    if (e->type == TI_KEY) {
        if (e->code == 3) { quit = 1; return; }
        if (e->code == 70) k = KEY_FIRE;            // F fires (Ctrl is no key on most terminals)
        else if (e->code == 69) k = KEY_USE;        // E opens, as Space does
        else k = dg_dkey(e->code);
        queue(e->down, k);
        return;
    }
    if (e->type == TI_MOUSE) {
        if (e->wheel) return;
        if (e->button >= 0) {
            if (e->down) buttons |= bit(e->button); else buttons &= ~bit(e->button);
            post_mouse(0);
            return;
        }
        if (lastx >= 0 && e->x != lastx) post_mouse((e->x - lastx) * (pix ? 4 : 64));
        lastx = e->x;
        return;
    }
    if (e->type == TI_KITTY) {                       // the terminal knows the kitty protocol: ask for its events
        out("\033[>11u");
        if (dbg) { fprintf(dbg, "%u kitty\n", (unsigned)plat_ms()); fflush(dbg); }
    }
    if (e->type == TI_MODE && e->code == 1016) pix = e->down == 1;
}

static void pump(void) {
    fd_set r;
    struct timeval tv;
    struct ti_ev e;
    int n;
    while (1) {
        FD_ZERO(&r); FD_SET(0, &r);
        tv.tv_sec = 0; tv.tv_usec = 0;
        if (select(1, &r, 0, 0, &tv) <= 0) break;
        if ((n = read(0, ib, IB)) <= 0) break;
        termin_feed(ib, n, (int)plat_ms());
    }
    while (termin_next(&e, (int)plat_ms()) != TI_NONE) handle(&e);
}

// The HUD row's line: what Doom's status bar shows, as text, while a level
// is played (empty otherwise), and the frames a second when FPS >= 0
static char *ammo_name[4] = { "BULL", "SHEL", "CELL", "RCKT" };
void dg_hud(char *b, int fps) {
    player_t *p;
    int am, n;
    b[0] = 0;
    if (gamestate != GS_LEVEL) return;
    p = &players[consoleplayer];
    am = weaponinfo[p->readyweapon].ammo;
    n = sprintf(b, " HEALTH %d%%  ARMOR %d%%  ", p->health, p->armorpoints);
    if (am >= 0 && am < 4) n += sprintf(b + n, "AMMO %d %s  ", p->ammo[am], ammo_name[am]);
    n += sprintf(b + n, "KEYS %s%s%s  ", p->cards[it_bluecard] || p->cards[it_blueskull] ? "B" : "-",
                 p->cards[it_yellowcard] || p->cards[it_yellowskull] ? "Y" : "-",
                 p->cards[it_redcard] || p->cards[it_redskull] ? "R" : "-");
    if (gamemode == commercial) n += sprintf(b + n, "MAP%02d", gamemap);
    else n += sprintf(b + n, "E%dM%d", gameepisode, gamemap);
    if (fps >= 0) sprintf(b + n, "  %d fps", fps);
}

// Doom's screen size as it was before -term made it the whole view: back
// before the config is saved (I_AtExit's run last-registered first, and
// M_SaveDefaults was registered at start-up)
static void blocks_back(void) { if (blocks0 >= 0) screenblocks = blocks0; }

// with -nosound in Doom's arguments: there is no sound card at the far end
static void nosound(void) {
    char **a;
    int i;
    if (M_CheckParm("-nosound")) return;
    if (!(a = (char **)malloc((myargc + 2) * sizeof(char *)))) return;
    i = 0;
    while (i < myargc) { a[i] = myargv[i]; ++i; }
    a[i++] = "-nosound";
    a[i] = 0;
    myargv = a;
    myargc = i;
}

// 1 when the game was started as tdoom (its name in /usr/games/bin, a link
// to doom.c4r; argv[0], a path or not, with or without .c4r): it plays in
// the terminal, as -term
int dgt_wanted(void) {
    char *n;
    n = M_GetExecutableName();
    return !strcmp(n, "tdoom") || !strcmp(n, "tdoom.c4r");
}

// termfb's colours for this terminal (the comment at the top): TF_16, or 0
// for 256; TF_CP437 with -termcp437
static int dgt_colours(void) {
    char *t, *ct;
    int f;
    f = M_CheckParm("-termcp437") ? TF_CP437 : 0;
    if (M_CheckParm("-term16")) return f | TF_16;
    if (M_CheckParm("-term256")) return f;
    t = getenv("TERM");
    ct = getenv("COLORTERM");
    if (ct && *ct) return f;
    if (!t || !*t || !strcmp(t, "dumb") || !strcmp(t, "ansi") || !strncmp(t, "linux", 5) ||
        !strncmp(t, "vt", 2) || !strncmp(t, "cons", 4)) return strstr(t ? t : "", "256") ? f : f | TF_16;
    if (!strcmp(t, "c4ix") && !da) return f | TF_16;
    return f;
}

// 1 when the game plays in this terminal, 0 when there is none to play in
int dgt_open(void) {
    struct termios t;
    int p;
    uint32_t t0;
    if (!isatty(0) || !isatty(1) || tcgetattr(0, &saved) < 0) return 0;
    if ((p = M_CheckParmWithArgs("-termsize", 1)) && sscanf(myargv[p + 1], "%dx%d", &capc, &capr) != 2) { capc = 160; capr = 50; }
    if ((p = M_CheckParmWithArgs("-termfps", 1)) && atoi(myargv[p + 1]) > 0) fpsms = 1000 / atoi(myargv[p + 1]);
    if (M_CheckParm("-termpoint")) flags |= TF_POINT;
    if ((p = M_CheckParmWithArgs("-termdebug", 1))) dbg = fopen(myargv[p + 1], "w");
    t = saved;
    t.c_iflag &= ~(IGNBRK | BRKINT | PARMRK | ISTRIP | INLCR | IGNCR | ICRNL | IXON);
    t.c_oflag &= ~OPOST;
    t.c_lflag &= ~(ECHO | ECHONL | ICANON | ISIG | IEXTEN);
    t.c_cflag &= ~(CSIZE | PARENB);
    t.c_cflag |= CS8;
    t.c_cc[VMIN] = 0;
    t.c_cc[VTIME] = 0;
    if (tcsetattr(0, TCSANOW, &t) < 0) return 0;
    raw_on = 1;
    on = 1;
    atexit(dgt_close);
    signal(SIGWINCH, onwinch);
    signal(SIGTERM, onquit);
    signal(SIGHUP, onquit);
    signal(SIGINT, onquit);
    termin_init(60);
    termin_tap(37, 30);                 // a tap of Left or Right turns a tic's worth
    termin_tap(39, 30);
    size();
    // the alternate screen, and the questions: the kitty protocol, then the
    // attributes every terminal but a console answers; the mouse, in pixels
    // if it can, and whether it can
    out("\033[?1049h\033[?25l\033[?u\033[c\033[?1003h\033[?1006h\033[?1016h\033[?1016$p");
    if (M_CheckParm("-termw32")) out("\033[?9001h");
    t0 = plat_ms();
    while (plat_ms() - t0 < 300) { pump(); usleep(10000); }
    // the colours, now that the answers are in (dgt_colours)
    flags |= dgt_colours();
    if (!termfb_init(1, cols, rows, flags)) { dgt_close(); return 0; }
    if (dbg) { fprintf(dbg, "%u colours %d%s da %d\n", (unsigned)plat_ms(), flags & TF_16 ? 16 : 256,
                       flags & TF_CP437 ? " cp437" : "", da); fflush(dbg); }
    nosound();
    return 1;
}

void dgt_frame(unsigned char *pixels, int *pal) {
    fd_set w;
    struct timeval tv;
    uint32_t now;
    if (quit) exit(0);
    if (winch) { winch = 0; size(); termfb_resize(cols, rows); }
    // the whole view, no status bar: the HUD row says what it said
    if (blocks0 < 0) {
        blocks0 = screenblocks;
        screenblocks = 11;
        R_SetViewSize(screenblocks, detailLevel);
        I_AtExit(blocks_back, true);
    }
    now = plat_ms();
    if (now - last < (uint32_t)fpsms) return;
    // a frame only when the terminal has room for one: dropped, never queued
    FD_ZERO(&w); FD_SET(1, &w);
    tv.tv_sec = 0; tv.tv_usec = 0;
    if (select(2, 0, &w, 0, &tv) <= 0) return;
    if (now - fpsat >= 1000) { fps = nframes; nframes = 0; fpsat = now; }
    dg_hud(hud, fps);
    termfb_hud(hud);
    if (termfb_frame(pixels, 320, 200, pal) < 0) exit(0);    // the terminal has gone
    ++nframes;
    last = now;
}

int dgt_key(int *pressed, unsigned char *key) {
    if (quit) exit(0);
    pump();
    if (kh == kt) return 0;
    *pressed = kq[kh] >> 8;
    *key = kq[kh] & 255;
    kh = (kh + 1) % KQ;
    return 1;
}
