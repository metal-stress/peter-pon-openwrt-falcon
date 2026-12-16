/* SPDX-License-Identifier: GPL-2.0-only */
/* slot_verify's verdict waits for the ECC scan only when the run asked for it: --no-ecc on a flash part with ECC is no
 * longer "incomplete" (exit 2) for a slot whose kernel and root file system were read whole.
 * Host test: make test-slot-verify-no-ecc */
#include "sv.h"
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

/* a slot read whole: a uImage, a squashfs root file system walked without a failure */
static void good_slot(struct si *s, struct sv_run *r)
{
	memset(s, 0, sizeof *s);
	memset(r, 0, sizeof *r);
	s->have_uimage = true;
	s->uimg.dcrc_done = s->uimg.dcrc_ok = true;
	s->rootfs_type = "squashfs";
	r->s = s;
	r->slot = 1;
	r->sb_crc = -1;
	r->walked = true;
	r->w.done = true;
	r->ecc.supported = true;                  /* a part with ECC (the flash door says so) */
}

int main(void)
{
	static struct si s;
	static struct sv_run r;
	static char buf[16384];
	strbuf sb;

	/* --no-ecc: not requested, so not scanned */
	good_slot(&s, &r);
	check("--no-ecc: verdict intact", !strcmp(sv_verdict(&r), "intact"));
	check("--no-ecc: exit 0", sv_exit_code(&r) == 0);
	sb_init(&sb, buf, sizeof buf);
	sv_render_text(&sb, &r);
	check("--no-ecc: the text says the ECC was not checked", strstr(buf, "not checked (--no-ecc)") != NULL);
	sb_init(&sb, buf, sizeof buf);
	sv_render(&sb, &r);
	check("--no-ecc: the document says requested false", strstr(buf, "\"requested\":false") != NULL);

	/* the scan asked for and not finished (the deadline came first): still incomplete, as before */
	good_slot(&s, &r);
	r.ecc.requested = true;
	r.ecc.scanned = true;
	check("scan cut short: incomplete", !strcmp(sv_verdict(&r), "incomplete") && sv_exit_code(&r) == 2);

	/* the scan asked for and finished clean */
	r.ecc.done = true;
	check("scan done: intact", !strcmp(sv_verdict(&r), "intact"));

	if (fails) {
		printf("slot_verify_no_ecc: %d failed\n", fails);
		return 1;
	}
	printf("slot_verify_no_ecc: all passed\n");
	return 0;
}
