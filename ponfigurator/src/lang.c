// SPDX-License-Identifier: GPL-2.0-only
/*
 * ponfigurator: the language of the module's pages (lang.h).
 */
#include "lang.h"
#include "probe.h"
#include "json/json.h"
#include <zlib.h>
#include <stdlib.h>
#include <string.h>

#define T_LANG 60000u
#define T_LANG_ADD 300000u          /* the package manager: it writes a few hundred KB to the flash */
#define FLASH_PAGE 16384u           /* the settings partition packs a file in pieces of this size */
#define DB_KB 64u                   /* the package manager's own records, written anew: 45 KB packed */
#define MARGIN_KB 128u              /* left free: two of the flash's blocks */

static const struct { const char *code, *name; } LANGS[] = {
	{ "ar", "العربية" }, { "it", "Italiano" }, { "ms", "Bahasa Melayu" }, { "pt", "Português" }, { "ru", "Русский" },
	{ "tr", "Türkçe" }, { "zh-cn", "简体中文" },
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

/* what the package takes in the settings partition, in KB. Its files are stored in it as they are, and the partition packs each
 * piece better than this does (measured: 198 to 271 KB, 214 to 292 by this) */
static unsigned flash_kb(const struct buf *apk)
{
	static unsigned char z[FLASH_PAGE + 1024];
	size_t sum = 0;
	for (size_t off = 0; off < apk->n; off += FLASH_PAGE) {
		uLong n = (uLong)(apk->n - off < FLASH_PAGE ? apk->n - off : FLASH_PAGE);
		uLongf zn = sizeof z;
		sum += (compress2(z, &zn, apk->p + off, n, 9) == Z_OK && zn < n ? zn : n) + 72;
	}
	return (unsigned)((sum + 1023) / 1024);
}

struct lang_state {
	char now[12];                       /* the pages' language as the settings name it, "" none */
	long free_kb;                       /* in the settings partition, -1 not read */
	bool there;                         /* the package is installed and its catalogues are in place */
};

static int state_read(struct transport *t, const char *code, struct lang_state *s)
{
	char cmd[600];
	struct tr_res r;
	memset(s, 0, sizeof *s);
	s->free_kb = -1;
	snprintf(cmd, sizeof cmd, TR_PATH_SET "echo \"L $(uci -q get luci.main.lang)\"; df -k /overlay | awk 'END { print \"F \" $(NF - 2) }'; "
		 "apk info -e luci-i18n-peterpon-%s >/dev/null 2>&1 && ls /usr/lib/lua/luci/i18n/*.%s.lmo >/dev/null 2>&1 && echo P; true",
		 code, code);
	int k = tr_run(t, cmd, NULL, 0, T_LANG, &r);
	bool ok = !k && !r.timed_out && r.rc == 0;
	for (const char *l = buf_str(&r.out); ok && *l; l = strchr(l, '\n') ? strchr(l, '\n') + 1 : "") {
		char *e;
		if (!strncmp(l, "L ", 2))
			lang_of_setting(l + 2, strcspn(l + 2, "\n"), s->now, sizeof s->now);
		else if (!strncmp(l, "F ", 2)) {
			s->free_kb = strtol(l + 2, &e, 10);
			if (e == l + 2)
				s->free_kb = -1;
		} else if (!strncmp(l, "P\n", 2))
			s->there = true;
	}
	tr_res_free(&r);
	return ok ? 0 : -1;
}

/* the package onto the module and into its pages: 0, or -1 with the reason in why */
static int package_add(struct transport *t, const struct buf *apk, const char *code, char *why, size_t cap)
{
	char path[64], cmd[300];
	snprintf(path, sizeof path, "/tmp/luci-i18n-peterpon-%s.apk", code);
	int rc = -1;
	if (tr_send(t, apk->p, apk->n, path))
		snprintf(why, cap, "the package could not be sent: %s", t->err);
	else {
		struct tr_res r;
		snprintf(cmd, sizeof cmd, TR_PATH_SET "/usr/libexec/package-manager-call install %s", path);
		int k = tr_run(t, cmd, NULL, 0, T_LANG_ADD, &r);
		struct jv d = jv_at(buf_str(&r.out), buf_str(&r.out) + r.out.n);
		char said[200] = "";
		if (!k && !r.timed_out && jv_get_s64(d, "code", -1) == 0)
			rc = 0;
		else {
			jv_get_str(d, "stderr", said, sizeof said);
			said[strcspn(said, "\r\n")] = 0;
			snprintf(why, cap, "the module's package manager did not install it%s%s", said[0] ? ": " : "",
				 k ? t->err : said);
		}
		tr_res_free(&r);
	}
	snprintf(cmd, sizeof cmd, TR_PATH_SET "rm -f %s", path);
	tr_clean(t, cmd);
	return rc;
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

int lang_add(struct transport *t, struct release *r, const char *list, char *text, size_t cap)
{
	struct { char code[16]; struct buf apk; } add[LANGS_MAX];
	struct lang_state s;
	const char *c = list;
	char code[16], first[16] = "", why[700] = "", m[64], names[300], files[700] = "", no[1800];
	char there[LANGS_LEN] = "", bad[LANGS_LEN] = "";     /* what the pages have now, and what was not added */
	unsigned n = 0, need = DB_KB + MARGIN_KB;
	long free_kb = -1;
	bool proven = true, room = true;
	int rc = 0;
	memset(add, 0, sizeof add);
	/* what is not there yet, each package proven, and the room for all of them: nothing is sent before */
	while (!why[0] && lang_next(&c, code, sizeof code)) {
		if (!first[0])
			snprintf(first, sizeof first, "%s", code);
		if (!strcmp(code, PAGES_ENGLISH))
			continue;
		if (state_read(t, code, &s))
			snprintf(why, sizeof why, "the module did not answer: %s", t->err);
		else if (s.there)
			lang_put(there, sizeof there, code);
		else if (n < LANGS_MAX) {
			free_kb = s.free_kb;
			member(code, m, sizeof m);
			snprintf(add[n].code, sizeof add[n].code, "%s", code);
			proven = release_get(r, m, &add[n].apk, why, sizeof why) == REL_OK;
			need += flash_kb(&add[n++].apk);
		}
	}
	if (!why[0] && n && free_kb < (long)need) {
		room = false;
		if (free_kb < 0)
			snprintf(why, sizeof why, "the module did not say how much room its settings partition has");
		else
			snprintf(why, sizeof why, "the module's settings partition has %ld KB free, and this needs %u KB", free_kb, need);
	}
	for (unsigned i = 0; i < n; i++) {
		if (!why[0] && !package_add(t, &add[i].apk, add[i].code, why, sizeof why) && (state_read(t, add[i].code, &s) || !s.there))
			snprintf(why, sizeof why, "it could not be read back on the module");
		if (!why[0])
			lang_put(there, sizeof there, add[i].code);
		buf_free(&add[i].apk);
	}

	/* the pages' language, where it is there; then what was not done */
	text[0] = 0;
	if (!strcmp(first, PAGES_ENGLISH) ? !why[0] : lang_in(there, first)) {
		rc = lang_use(t, first, text, cap);
		lang_names(there, names, sizeof names);
		if (!rc && !strcmp(there, first))
			snprintf(text, cap, C_("The module's pages have %s now"), names);
		else if (!rc && there[0])
			snprintf(text, cap, C_("The module's pages have %s now, and open in %s"), names, lang_name(first));
	}
	if (!why[0])
		return rc;
	for (c = list; lang_next(&c, code, sizeof code);) {
		if (!strcmp(code, PAGES_ENGLISH) || lang_in(there, code))
			continue;
		lang_put(bad, sizeof bad, code);
		member(code, m, sizeof m);
		snprintf(files + strlen(files), sizeof files - strlen(files), "%simages/%s", files[0] ? ", " : "", m);
	}
	lang_names(bad, names, sizeof names);
	snprintf(no, sizeof no, "%s %s not added to the module's pages: %s. ", names, strchr(bad, ',') ? "were" : "was", why);
	if (!proven)
		snprintf(no + strlen(no), sizeof no - strlen(no), "Download the release again.");
	else
		snprintf(no + strlen(no), sizeof no - strlen(no), "By hand%s: System > Software > Upload Package on the module's pages, with "
			 "%s from the release.", room ? "" : ", once there is room", files);
	say_more(text, cap, no);
	return -1;
}

int lang_verb_open(struct lang_verb *v, const char *address, const char *login, const char *password, const char *release,
		   const char *given, char *err, size_t errlen)
{
	char code[16];
	memset(v, 0, sizeof *v);
	int rc = release_open(release, &v->rel, err, errlen);
	if (rc)
		return rc;
	for (const char *c = given; lang_next(&c, code, sizeof code);) {
		bool english = !v->list[0] && !strcmp(code, PAGES_ENGLISH_ARG);
		if (!english && !lang_offered(&v->rel, code)) {
			snprintf(err, errlen, "Peter-Pon %s has no language '%s'. Nothing was written", v->rel.label, code);
			return RC_REFUSED;
		}
		lang_put(v->list, sizeof v->list, english ? PAGES_ENGLISH : code);
	}
	static struct facts f;
	struct buf json = { 0 }, words = { 0 };
	struct probe_view pv;
	rc = engine_open(&v->t, &f, address, login, password, &json, &words, &pv, err, errlen);
	buf_free(&json);
	buf_free(&words);
	facts_free(&f);
	if (rc)
		return rc;
	v->open = true;
	if (strcmp(pv.verdict, "peterpon"))
		snprintf(err, errlen, "this module does not run Peter-Pon: a language is added to Peter-Pon's pages. Nothing was written");
	else if (strcmp(pv.revision, v->rel.label))
		snprintf(err, errlen, "the module runs Peter-Pon %s and this release is %s: a language belongs to the pages of its own release. "
			 "Nothing was written", pv.revision, v->rel.label);
	else
		return RC_OK;
	return RC_REFUSED;
}

void lang_verb_close(struct lang_verb *v)
{
	if (v->open)
		tr_close(&v->t);
	release_close(&v->rel);
	memset(v, 0, sizeof *v);
}
