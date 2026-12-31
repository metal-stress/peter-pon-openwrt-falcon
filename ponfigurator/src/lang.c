// SPDX-License-Identifier: GPL-2.0-only
/*
 * ponfigurator: the language of the module's pages (lang.h).
 */
#include "lang.h"
#include "probe.h"
#include "json/json.h"
#include <stdlib.h>
#include <string.h>

#define T_LANG 60000u

static const struct { const char *code, *name; } LANGS[] = {
	{ "ar", "العربية" }, { "it", "Italiano" }, { "ms", "Bahasa Melayu" }, { "pt", "Português" }, { "ru", "Русский" },
	{ "tr", "Türkçe" }, { "uk", "Українська" }, { "vi", "Tiếng Việt" }, { "zh-cn", "简体中文" },
};
#define NLANGS (sizeof LANGS / sizeof LANGS[0])

const char *lang_name(const char *code)
{
	if (!strcmp(code, PAGES_ENGLISH))
		return "English";
	for (size_t i = 0; i < NLANGS; i++)
		if (!strcmp(code, LANGS[i].code))
			return LANGS[i].name;
	return NULL;
}

bool lang_next(const char **list, char *code, size_t cap)
{
	const char *c = *list + strspn(*list, ", ");
	size_t n = strcspn(c, ", ");
	snprintf(code, cap, "%.*s", (int)n, c);
	*list = c + n;
	return n > 0;
}

bool lang_in(const char *list, const char *code)
{
	char c[16];
	while (lang_next(&list, c, sizeof c))
		if (!strcmp(c, code))
			return true;
	return false;
}

void lang_put(char *list, size_t cap, const char *code)
{
	size_t n = strlen(list);
	if (code[0] && !lang_in(list, code) && n + strlen(code) + 2 <= cap)
		snprintf(list + n, cap - n, "%s%s", n ? "," : "", code);
}

void lang_names(const char *list, char *out, size_t cap)
{
	char c[16];
	size_t n = 0;
	out[0] = 0;
	while (n < cap && lang_next(&list, c, sizeof c))
		n += (size_t)snprintf(out + n, cap - n, "%s%s", n ? ", " : "", lang_name(c) ? lang_name(c) : c);
}

void lang_of_setting(const char *s, size_t n, char *code, size_t cap)
{
	snprintf(code, cap, "%.*s", (int)n, s);
	for (char *c = code; *c; c++)
		if (*c == '_')
			*c = '-';
	if (n >= cap || !lang_name(code))
		code[0] = 0;
}

static void member(const char *code, char *out, size_t cap)
{
	snprintf(out, cap, "lang/luci-i18n-peterpon-%s.apk", code);
}

bool lang_offered(const struct release *r, const char *code)
{
	char m[64];
	member(code, m, sizeof m);
	return strcmp(code, PAGES_ENGLISH) && lang_name(code) && release_lists(r, m);
}

void lang_list_json(const struct release *r, struct buf *out)
{
	bool any = false;
	buf_adds(out, "[");
	for (size_t i = 0; i < NLANGS; i++)
		if (lang_offered(r, LANGS[i].code)) {
			buf_printf(out, "%s{\"code\":\"%s\",\"name\":\"%s\"}", any ? "," : "", LANGS[i].code, LANGS[i].name);
			any = true;
		}
	buf_adds(out, "]");
}

struct lang_state {
	char now[12];                       /* the pages' language as the settings name it, "" none */
	bool there;                         /* the package is installed and its catalogues are in place */
};

static int state_read(struct transport *t, const char *code, struct lang_state *s)
{
	char cmd[600];
	struct tr_res r;
	memset(s, 0, sizeof *s);
	snprintf(cmd, sizeof cmd, TR_PATH_SET "echo \"L $(uci -q get luci.main.lang)\"; apk info -e luci-i18n-peterpon-%s >/dev/null 2>&1 && "
		 "ls /usr/lib/lua/luci/i18n/*.%s.lmo >/dev/null 2>&1 && echo P; true", code, code);
	int k = tr_run(t, cmd, NULL, 0, T_LANG, &r);
	bool ok = !k && !r.timed_out && r.rc == 0;
	for (const char *l = buf_str(&r.out); ok && *l; l = strchr(l, '\n') ? strchr(l, '\n') + 1 : "") {
		if (!strncmp(l, "L ", 2))
			lang_of_setting(l + 2, strcspn(l + 2, "\n"), s->now, sizeof s->now);
		else if (!strncmp(l, "P\n", 2))
			s->there = true;
	}
	tr_res_free(&r);
	return ok ? 0 : -1;
}

static int setting_write(struct transport *t, const char *code)
{
	char in[80];
	struct tr_res r;
	int n = snprintf(in, sizeof in, "set luci.main.lang='%s'\ncommit luci\n", code);
	for (char *c = in; *c; c++)
		if (*c == '-')
			*c = '_';
	int k = tr_run(t, TR_PATH_SET "uci batch", in, (size_t)n, T_LANG, &r);
	bool ok = !k && !r.timed_out && r.rc == 0;
	tr_res_free(&r);
	return ok ? 0 : -1;
}

int lang_use(struct transport *t, const char *code, char *text, size_t cap)
{
	bool english = !strcmp(code, PAGES_ENGLISH);
	const char *why = NULL;
	struct lang_state s;
	if (state_read(t, code, &s))
		why = N_("the module did not answer");
	else if (!english && !s.there)
		why = N_("the firmware it runs does not have it");
	else if (strcmp(s.now, code) && setting_write(t, code))
		why = N_("the module did not store the setting");
	else if (state_read(t, code, &s) || strcmp(s.now, code))
		why = N_("it could not be read back on the module");
	if (why)
		snprintf(text, cap, N_("The language of the module's pages was not changed to %s: %s. By hand: System > System > Language and "
			 "Style on the module's pages."), lang_name(code), why);
	else
		snprintf(text, cap, N_("The module's pages are in %s"), lang_name(code));
	return why ? -1 : 0;
}
