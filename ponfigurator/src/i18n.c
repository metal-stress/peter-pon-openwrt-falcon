// SPDX-License-Identifier: GPL-2.0-only
/*
 * ponfigurator: the pages in the reader's language (i18n.h).
 */
#include "i18n.h"
#include "lang.h"
#include "i18n_data.h"
#include <string.h>

void i18n_list_json(struct buf *out)
{
	bool any = false;
	buf_adds(out, "[");
	for (size_t i = 0; I18N[i].code; i++)
		if (lang_name(I18N[i].code)) {      /* (not the keys) */
			buf_printf(out, "%s{\"code\":\"%s\",\"name\":\"%s\"}", any ? "," : "", I18N[i].code, lang_name(I18N[i].code));
			any = true;
		}
	buf_adds(out, "]");
}

const void *i18n_get(const char *file, size_t *n)
{
	const char *dot = strrchr(file, '.');
	for (size_t i = 0; dot && !strcmp(dot, ".json") && I18N[i].code; i++)
		if (strlen(I18N[i].code) == (size_t)(dot - file) && !strncmp(file, I18N[i].code, (size_t)(dot - file))) {
			*n = I18N[i].n;
			return I18N[i].gz;
		}
	return NULL;
}
