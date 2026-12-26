/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * ponfigurator: the system's own file dialog, for the page's "Browse…" buttons. A page gets no path from the browser, so this
 * program, which runs on the same computer, opens the dialog and gives the page the path chosen.
 *   Windows  IFileOpenDialog / IFileSaveDialog, owned by a small window of this program's that stays on top, so the dialog comes
 *            up in front of the browser
 *   macOS    osascript: "choose folder", "choose file name"
 *   Linux    zenity, else kdialog; without either, or without a desktop, there is no dialog and the page shows no button
 * A helper program is started directly, never through a shell: what the page gives it is an argument, not a command.
 * ONE dialog at a time, in a thread of its own: the pages go on answering while it is open.
 */
#ifndef PONF_DIALOG_H
#define PONF_DIALOG_H

#include "ponf.h"

enum { DIALOG_FOLDER, DIALOG_SAVE };        /* choose a folder · name a file to write */
bool dialog_there(void);
/* open one; start: the path it begins at (a folder, or the file's suggested path; what is missing of it is left out). false: one
 * is open already, or it could not be started */
bool dialog_open(int kind, const char *start);
/* {"open":true} while it is; then {"open":false,"path":PATH (a file's ends with .bin) | null (cancelled),"error":TEXT | null}, until the next one */
void dialog_json(struct buf *out);
void dialog_quit(void);                     /* the program ends: an open one goes with it */

#endif
