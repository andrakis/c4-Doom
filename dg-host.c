// dg-host.c -- the port's platform on a host, built with gcc (make
// doom-host): no window and no sound. The reference the c4lc build is
// held to: a -timedemo's frames are checksummed (dg-sum.c).
//
// With -term the frames also go through c4's termfb (games/common), as
// `doom -term` sends them to a terminal: -termsize COLSxROWS (80x25), to
// -termout FILE (else stdout), -termgrid FILE the cells each frame meant
// (two bytes a cell, for the decoder test), -termraw FILE the frames
// themselves (320x200 pixels and 256 palette words each, for
// termfb-bench), -termpoint one sample a pixel, -term16 a console's 16
// colours (TF_16), -termcp437 CP437's blocks (TF_CP437). At the end a line of the
// frames' sizes (termfb_report). -term without -termout plays in this
// terminal, as `doom -term` does on C4IX (dg-term.c).

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/time.h>
#include "doomgeneric.h"
#include "m_argv.h"
#include "termfb.h"

static int term, tcols = 80, trows = 25;
static int iterm;                       // -term with no -termout: played in this terminal (dg-term.c)
int  dgt_open(void);
void dgt_frame(unsigned char *pixels, int *pal);
int  dgt_key(int *pressed, unsigned char *key);
void dg_hud(char *b, int fps);
static char hud[256];
static FILE *gridf, *rawf;

static void term_end(void) {
    termfb_close();
    termfb_report("doom");
    if (gridf) fclose(gridf);
    if (rawf) fclose(rawf);
}

void DG_Init() {
    int p, fd;
    if (!M_CheckParm("-term")) return;
    if (!M_CheckParm("-termout")) {
        if (!(iterm = dgt_open())) { fprintf(stderr, "doom: -term: there is no terminal here\n"); exit(1); }
        return;
    }
    if ((p = M_CheckParmWithArgs("-termsize", 1)) && sscanf(myargv[p + 1], "%dx%d", &tcols, &trows) != 2) {
        fprintf(stderr, "doom: -termsize COLSxROWS\n");
        exit(1);
    }
    fd = 1;
    if ((p = M_CheckParmWithArgs("-termout", 1)) && (fd = open(myargv[p + 1], O_WRONLY | O_CREAT | O_TRUNC, 0644)) < 0) {
        perror(myargv[p + 1]);
        exit(1);
    }
    if ((p = M_CheckParmWithArgs("-termgrid", 1)) && !(gridf = fopen(myargv[p + 1], "wb"))) {
        perror(myargv[p + 1]);
        exit(1);
    }
    if ((p = M_CheckParmWithArgs("-termraw", 1)) && !(rawf = fopen(myargv[p + 1], "wb"))) {
        perror(myargv[p + 1]);
        exit(1);
    }
    if (!termfb_init(fd, tcols, trows, TF_STATS | (M_CheckParm("-termpoint") ? TF_POINT : 0) |
                     (M_CheckParm("-term16") ? TF_16 : 0) | (M_CheckParm("-termcp437") ? TF_CP437 : 0))) {
        fprintf(stderr, "doom: termfb: no memory\n");
        exit(1);
    }
    term = 1;
    atexit(term_end);
}

void DG_DrawFrame() {}
void DG_DrawFrame8(unsigned char *pixels, int *pal) {
    if (iterm) { dgt_frame(pixels, pal); return; }
    if (!term) return;
    dg_hud(hud, 0 - 1);
    termfb_hud(hud);
    if (termfb_frame(pixels, 320, 200, pal) < 0) { fprintf(stderr, "doom: termfb: write failed\n"); exit(1); }
    if (gridf) fwrite(termfb_grid(), 2, tcols * (trows - TF_HUD), gridf);
    if (rawf) { fwrite(pixels, 1, 320 * 200, rawf); fwrite(pal, 4, 256, rawf); }
}
void plat_sleep(uint32_t ms) { usleep(ms * 1000); }
uint32_t plat_ms(void) {
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return tv.tv_sec * 1000 + tv.tv_usec / 1000;
}
int DG_GetKey(int *pressed, unsigned char *key) { return iterm ? dgt_key(pressed, key) : 0; }
void DG_SetWindowTitle(const char *title) { (void)title; }

int main(int argc, char **argv) {
    doomgeneric_Create(argc, argv);
    for (;;) doomgeneric_Tick();
    return 0;
}
