/* SPDX-License-Identifier: GPL-2.0-only */
/* jv_str and jv_get_str: a string that does not fit leaves what fit, terminated, so a caller that ignores the false result
 * (agent.c reads journal ids, kinds and targets that way) never reads past its buffer. Host test: make test-jv-str */
#include "json/json.h"
#include <stdio.h>
#include <string.h>

static int fails;

static void check(const char *what, bool ok)
{
	if (!ok) {
		printf("FAIL %s\n", what);
		fails++;
	}
}

/* out filled with 'X' first: a cut the function left unterminated still reads as 'X' at out[0] */
static void expect(const char *name, const char *doc, const char *path, u32 cap, bool want_ok, const char *want)
{
	char out[64];
	memset(out, 'X', sizeof out);
	struct jv d = jv_at(doc, doc + strlen(doc));
	bool ok = jv_get_str(d, path, out, cap);
	char what[160];
	snprintf(what, sizeof what, "%s: result", name);
	check(what, ok == want_ok);
	snprintf(what, sizeof what, "%s: text", name);
	check(what, memchr(out, 0, cap) != NULL && strcmp(out, want) == 0);
}

int main(void)
{
	/* the history line of agent.c: a 24-character id into char eid[24] */
	expect("id as long as the buffer", "{\"id\":\"abcdefghijklmnopqrstuvwx\"}", "id", 24, false, "abcdefghijklmnopqrstuvw");
	expect("id one shorter", "{\"id\":\"abcdefghijklmnopqrstuvw\"}", "id", 24, true, "abcdefghijklmnopqrstuvw");
	/* a \u escape whose bytes do not fit */
	expect("escape past the end", "{\"k\":\"ab\\u00e9\"}", "k", 4, false, "ab");
	expect("escape that fits", "{\"k\":\"ab\\u00e9\"}", "k", 5, true, "ab\xc3\xa9");
	/* a lone surrogate is no character */
	expect("lone surrogate", "{\"k\":\"a\\ud800b\"}", "k", 16, false, "a");
	/* not a string, and absent */
	expect("a number", "{\"k\":12}", "k", 16, false, "");
	expect("absent", "{\"k\":\"v\"}", "x", 16, false, "");

	/* jv_str directly, out not pre-set by jv_get_str: a non-string leaves out as the caller set it (pf_doc.c's "?") */
	char out[8] = "?";
	const char *num = "12";
	check("jv_str on a number", !jv_str(jv_at(num, num + 2), out, sizeof out) && strcmp(out, "?") == 0);
	memset(out, 'X', sizeof out);
	const char *lng = "\"0123456789\"";
	check("jv_str too long", !jv_str(jv_at(lng, lng + strlen(lng)), out, sizeof out) && strcmp(out, "0123456") == 0);

	if (fails) {
		printf("jv_str: %d failed\n", fails);
		return 1;
	}
	printf("jv_str: all passed\n");
	return 0;
}
