/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * ponfigurator: the pages in the reader's language. i18n/CODE.po are the translations, checked and packed at build time by
 * tools/i18n.py; the page (app.js) asks for the English texts and for one language's, and puts one for the other. The console
 * is in English, and so is every text this program makes: the page recognises it by its format (N_() in ponf.h).
 */
#ifndef PONF_I18N_H
#define PONF_I18N_H

#include "ponf.h"

/* [{"code","name"},...]: the languages the pages can be shown in besides English */
void i18n_list_json(struct buf *out);
/* "keys.json" (the English texts) or "CODE.json" (theirs, in the same order), packed with gzip; NULL: no such file */
const void *i18n_get(const char *file, size_t *n);

#endif
