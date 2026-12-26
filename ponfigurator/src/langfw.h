/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * ponfigurator: languages of the module's pages built into the release's firmware file, as if the firmware had been built with
 * them. The pages then have them from the first start, a reset to defaults keeps them, and the settings partition gives no room.
 *
 * THE RULES — nothing it has not proven:
 *   1. the firmware is the release's, by its checksums (release.h); the language data (LANGFW_DATA, one file of the release, made
 *      with it) is proven by its folder's list and names the ONE firmware it belongs to: this one, or it is refused;
 *   2. the file system is read with erofs-utils' own reader and REBUILT, unchanged, with erofs-utils' own mkfs and the build's
 *      options: the result must be the release's byte for byte, or nothing is made (this is what proves that the program does on
 *      THIS computer what the build did);
 *   3. the languages go in as the build would have put them (fw_apkdb.c), the new file system is built the same way, read back,
 *      and every path, type, mode, owner, content and link target compared with what was meant;
 *   4. the result must fit as the build and the module's own upgrade check require (fw.h SLOT_IMAGE0: it then fits every slot
 *      the firmware runs in); its kernel and metadata are the release's, byte for byte, and it passes the checks of 1 to 3 on a
 *      firmware file again.
 * The release's file is never changed. English is in the firmware already: nothing to build.
 */
#ifndef PONF_LANGFW_H
#define PONF_LANGFW_H

#include "engine.h"
#include "lang.h"
#include "release.h"

#define LANGFW_DATA "lang/languages.tar"

struct langfw {
	struct buf img;                     /* the firmware file, empty: none was built */
	char name[200];                     /* peter-pon-rNNN-CODES-sysupgrade.bin */
	char codes[LANGS_LEN];              /* the languages in it (lang.h), "" none */
	char langs[300];                    /* their names, joined */
	char md5[33], sha256[65];
	unsigned blocks_left;               /* of 64 KiB, for the settings, in image 0 */
};

/* can this language be built into this release's firmware (a code of lang.h's; the release has the data and its package) */
bool langfw_offered(const struct release *r, const char *code);
/* [{"code","name"},…]: the languages that can */
void langfw_list_json(const struct release *r, struct buf *out);
/* list: the languages (lang.h). pages: the one the pages open in where the module's settings name none (one of the list, or
 * PAGES_ENGLISH), NULL: that stays the browser's to say. RC_OK; RC_REFUSED (a language the release has not or named twice, a
 * damaged release, no room in the slot) or RC_FAIL (this computer cannot do it, or the user stopped it) with err: nothing was
 * made. It takes about a quarter of a minute */
int langfw_build(struct release *r, const char *list, const char *pages, const struct progress *p, struct langfw *out, char *err,
		 size_t errlen);
void langfw_free(struct langfw *f);

/* alone, without a module: the release's firmware with these languages into the new file `file` (NULL: its name in the folder
 * the program was started in). given: the first is the pages' (or none). result: the document. RC_* and err as above: no file is
 * left */
int engine_firmware(const char *release, const char *given, const char *file, const struct progress *p, struct buf *result,
		    char *err, size_t errlen);
/* the sentence it ends with: how the file goes onto a module */
#define LANGFW_NEXT N_("Write it from System > Backup / Flash Firmware on the module's pages.")

#endif
