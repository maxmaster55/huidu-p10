/* POSIX terminal helpers shared by pacman_sim and pacman_card. */
#ifndef PM_TERM_H
#define PM_TERM_H
#include <stdio.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>
#include <sys/select.h>
#include "pacman.h"

static struct termios pm_saved_tio;
static int pm_tio_on;
static void pm_term_restore(void)
{
    if (pm_tio_on) { tcsetattr(0, TCSANOW, &pm_saved_tio); pm_tio_on = 0; }
}
static int pm_term_raw(void)
{
    struct termios t;
    if (!isatty(0) || tcgetattr(0, &pm_saved_tio)) return -1;
    t = pm_saved_tio;
    t.c_lflag &= (tcflag_t)~(ICANON | ECHO);
    t.c_cc[VMIN] = 0; t.c_cc[VTIME] = 0;
    tcsetattr(0, TCSANOW, &t);
    pm_tio_on = 1;
    return 0;
}
/* Waits up to ms for keys; returns last direction seen (PM_NONE if none),
 * sets *quit on q/Esc-Esc/Ctrl-C. */
static pm_dir_t pm_term_poll(unsigned ms, int *quit)
{
    pm_dir_t d = PM_NONE;
    fd_set fs; struct timeval tv;
    unsigned char b[32]; ssize_t n, i;
    FD_ZERO(&fs); FD_SET(0, &fs);
    tv.tv_sec = ms / 1000; tv.tv_usec = (ms % 1000) * 1000;
    if (select(1, &fs, NULL, NULL, &tv) <= 0) return PM_NONE;
    n = read(0, b, sizeof b);
    for (i = 0; i < n; i++) {
        if (b[i] == 'q' || b[i] == 3) *quit = 1;
        else if (b[i] == 'w' || b[i] == 'W') d = PM_UP;
        else if (b[i] == 's' || b[i] == 'S') d = PM_DOWN;
        else if (b[i] == 'a' || b[i] == 'A') d = PM_LEFT;
        else if (b[i] == 'd' || b[i] == 'D') d = PM_RIGHT;
        else if (b[i] == 27 && i + 2 < n && b[i + 1] == '[') {
            switch (b[i + 2]) { case 'A': d = PM_UP; break; case 'B': d = PM_DOWN; break;
                                case 'C': d = PM_RIGHT; break; case 'D': d = PM_LEFT; break; }
            i += 2;
        }
    }
    return d;
}
#endif
