/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * ponfigurator: the language of the module's pages. The firmware's web pages are in English; a release carries each other
 * language as one package (images/lang/luci-i18n-peterpon-CODE.apk). An installation builds it into the firmware file
 * (langfw.h). Here is what is done on a module that runs: the setting that names the pages' language, and the verb `language`,
 * which puts the packages in by the module's own package manager, as System > Software > Upload Package does it:
 * package-manager-call install FILE (`apk add FILE`, its signature checked by the module).
 * THE RULES: each package is proven by the release's own images/lang/SHA256SUMS; the release is the one that runs (the
 * catalogues belong to its pages); the settings partition must have room for all of them before anything is sent; the outcome
 * is read back. English adds nothing and removes nothing.
 * A LIST OF LANGUAGES is their codes, comma- or blank-separated. Where a user gives one, the first is the pages' language, and
 * may be none: English, which every firmware has.
 */
#ifndef PONF_LANG_H
#define PONF_LANG_H

#include "engine.h"
#include "release.h"
#include "tr.h"

#define PAGES_ENGLISH "en"
#define PAGES_ENGLISH_ARG "none"            /* how a user names it */
#define LANGS_MAX 16                        /* languages in a list, and its length */
#define LANGS_LEN 200
/* a language's own name for its code (ru, zh-cn, …), "English" for PAGES_ENGLISH; NULL: not one of ours */
const char *lang_name(const char *code);
/* the next code of a list, *list moved behind it; false at its end (one too long is cut, and then none of ours) */
bool lang_next(const char **list, char *code, size_t cap);
bool lang_in(const char *list, const char *code);
/* code at the end of the list, once */
void lang_put(char *list, size_t cap, const char *code);
/* the names of a list's languages, joined (a code that is none of ours as it is) */
void lang_names(const char *list, char *out, size_t cap);
/* the module's setting (luci.main.lang, zh_cn) as a code of ours or PAGES_ENGLISH, "" when it names none (LuCI then follows
 * the browser, among the languages it has) */
void lang_of_setting(const char *setting, size_t n, char *code, size_t cap);
/* does the release carry it (its checksum list names the package) */
bool lang_offered(const struct release *r, const char *code);
/* [{"code","name"},…]: the languages the release carries */
void lang_list_json(const struct release *r, struct buf *out);
/* make a language the module has (PAGES_ENGLISH: always) its pages': 0 done, -1 not; text: what was done, or why not and how to
 * do it by hand */
int lang_use(struct transport *t, const char *code, char *text, size_t cap);
/* the same with the first of the list, all of its languages added to the pages of the module that runs the release r before,
 * where they are not there */
int lang_add(struct transport *t, struct release *r, const char *list, char *text, size_t cap);

/* the console's verb, on a module that runs the release already: everything before its confirmation, then the rest */
struct lang_verb {
	struct transport t;
	bool open;
	struct release rel;
	char list[LANGS_LEN];               /* (PAGES_ENGLISH for none) */
};
int lang_verb_open(struct lang_verb *v, const char *address, const char *login, const char *password, const char *release,
		   const char *given, char *err, size_t errlen);
void lang_verb_close(struct lang_verb *v);

#endif
