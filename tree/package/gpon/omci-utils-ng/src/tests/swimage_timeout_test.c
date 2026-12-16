/* SPDX-License-Identifier: GPL-2.0-only */
/* The 15-minute download timer of ME 7 (software image) fires from omcid_swimage_tick when it is due: an OLT that starts a
 * download and then sends nothing more leaves no download open, its capture removed and its record "timeout". The OLT's
 * Start goes in through msg_handle as a baseline frame; the clock is the equip clock hook, the capture file a stand-in that
 * counts its calls. Host test: make test-swimage-timeout */
#include "omcid.h"
#include "omcid_equip.h"
#include "omcid_oltreq.h"
#include "omcid_swimage.h"
#include <stdio.h>
#include <string.h>

static u64 g_now_us = 1000000u;
static u64 clock_us(void *user)
{
	(void)user;
	return g_now_us;
}

/* the capture file: begun, written, ended (keep or remove); plenty of memory */
static u32 g_cap_begun, g_cap_ended, g_cap_kept;
static long mem_kb(void *user)
{
	(void)user;
	return 1L << 20;
}
static int cap_begin(void *user, u32 size)
{
	(void)user, (void)size;
	g_cap_begun++;
	return 0;
}
static int cap_write(void *user, const u8 *p, u32 n)
{
	(void)user, (void)p, (void)n;
	return 0;
}
static int cap_end(void *user, bool keep, char *path, u32 cap)
{
	(void)user;
	g_cap_ended++;
	g_cap_kept += keep;
	if (cap) path[0] = 0;
	return 0;
}

/* a baseline Start software download (action 19, AR set) for ME 7 instance img: window 31, image size */
static u32 start_frame(u8 *f, u16 img, u32 size)
{
	memset(f, 0, 44);
	f[0] = 0x12, f[1] = 0x34;                  /* TCI */
	f[2] = 0x40 | OMCI_ACT_SW_DL_START;        /* AR + action */
	f[3] = 0x0a;                               /* baseline */
	f[4] = 0, f[5] = 7;                        /* class 7 */
	f[6] = (u8)(img >> 8), f[7] = (u8)img;
	f[8] = 31;                                 /* window size - 1 */
	f[9] = (u8)(size >> 24), f[10] = (u8)(size >> 16), f[11] = (u8)(size >> 8), f[12] = (u8)size;
	f[13] = 1;                                 /* one circuit pack */
	return 44;                                 /* the frame as the driver hands it over: without its 4-byte trailer */
}

static int fails;
static void check(const char *what, bool ok)
{
	if (!ok) {
		printf("FAIL %s\n", what);
		fails++;
	}
}

int main(void)
{
	static struct mib mib;
	static struct omci_ctx ctx;
	struct omcid_equip_hooks eh = { .clock_us = clock_us };
	u8 req[48], rsp[OMCID_CORE_MSG_MAX];
	u32 state = 9, bytes = 0, size = 0, img = 1;

	struct omcid_swimage_hooks sh = { .mem_kb = mem_kb, .cap_begin = cap_begin, .cap_write = cap_write,
					  .cap_end = cap_end };
	struct omcid_swdl_status st;

	omcid_equip_hooks_set(&eh);
	omcid_swimage_config_reset();
	omcid_swimage_hooks_set(&sh);
	mib_init(&mib);
	ctx.mib = &mib;
	/* the two images, as the vendor's MIB template creates them (this test loads no template); no boot snapshot was read,
	 * so neither image is committed or active and a Start for image 1 is accepted */
	check("ME 7 instances", mib_me_create(&mib, OMCID_SWIMAGE_CLASS, 0, NULL) && mib_me_create(&mib, OMCID_SWIMAGE_CLASS, 1, NULL));

	int n = msg_handle(&ctx, &mib, req, start_frame(req, (u16)img, 100000u), rsp, sizeof rsp);
	check("the Start is answered 0", n > 8 && rsp[8] == OMCI_MR_OK);
	check("the download is open after the Start", omcid_swimage_dl_state(img, &state, &bytes, &size) && state == 1);
	check("its capture is begun", g_cap_begun == 1 && g_cap_ended == 0);

	/* a little under 15 minutes: still open */
	g_now_us += 899u * 1000000u;
	omcid_swimage_tick(g_now_us / 1000u);
	check("still open after 899 s", omcid_swimage_dl_state(img, &state, &bytes, &size) && state == 1);

	/* past 15 minutes, no ME 7 request in between: the tick ends it */
	g_now_us += 2u * 1000000u;
	omcid_swimage_tick(g_now_us / 1000u);
	check("ended by the tick after 901 s", omcid_swimage_dl_state(img, &state, &bytes, &size) && state == 0);
	check("its capture removed", g_cap_ended == 1 && g_cap_kept == 0);
	omcid_swimage_dl_status(&st);
	check("its record says timeout", st.outcome == OMCID_SWDL_OUT_TIMEOUT);

	/* later ticks: nothing more to end */
	g_now_us += 10u * 1000000u;
	omcid_swimage_tick(g_now_us / 1000u);
	check("the capture is ended once", g_cap_ended == 1);

	if (fails) {
		printf("swimage_timeout: %d failed\n", fails);
		return 1;
	}
	printf("swimage_timeout: all passed\n");
	return 0;
}
