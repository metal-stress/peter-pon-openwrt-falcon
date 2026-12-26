/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * ponfigurator: this program's own folders in the system's temporary one (the release a page sent, a firmware being built), and that
 * none stays behind.
 * A FOLDER is TMP/ponfigurator-XXXXXXXXXXXXXXXX (random, 0700) with a file `lock` in it that this process holds locked for as long as
 * it uses it. It goes when it is dropped, when the program ends, and when it is ended: Ctrl-C, SIGTERM, SIGHUP; on Windows Ctrl-C,
 * the console window closed, a log-off. What even so stays (a power cut, a kill that cannot be caught) goes at a later start: a
 * folder of this name, of this user alone, whose lock nobody holds. One without a lock is left alone: whose it is cannot be told.
 */
#ifndef PONF_PRIV_H
#define PONF_PRIV_H

#include "ponf.h"

void priv_init(void);                               /* once, at the start: the signals, the end, what earlier runs left */
int priv_dir(char *out, size_t cap);                /* a new folder: 0 and its path, or -1 */
void priv_file(const char *dir, const char *name);  /* a file that is going to be made in it: it goes with the folder */
void priv_drop(const char *dir);                    /* the folder and its files */
void priv_signal(int sig);                          /* this signal ends the program again, cleaning up (bar.h lends itself Ctrl-C) */
void priv_child(long long child);                   /* a child that works in such a folder, ended with this program (0: none) */

#endif
