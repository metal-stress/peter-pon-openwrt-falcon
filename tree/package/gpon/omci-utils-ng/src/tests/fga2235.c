// SPDX-License-Identifier: GPL-2.0-only
#include "omcid_alarm.h"
#include "omcid_config.h"
#include "omcid_equip.h"
#include "omcid_library.h"
#include "omcid_pm.h"
#include "omcid_present.h"
#include "omcid_profile.h"
#include "omcid_uni.h"
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static struct omcid_cfg cfg;
static struct omci_ctx ctx;
static struct mib mib;
static const u8 mac[] = { 0, 0, 0x5e, 0, 0x53, 1 };
static const u8 ip_mac[] = { 0, 0, 0x5e, 0, 0x53, 2 };
static const u8 link_local[16] = { 0xfe, 0x80, [15] = 1 };
static u32 tx_frames = 100, rx_frames = 200, oversized = 3;

static long read_file(void *user, const char *path, char *buf, u32 cap)
{
	char vendor_path[1024];
	if (path[0] == '/') {
		const char *dir = getenv("OMNG_TEST_MIBS");
		if (!dir || strcmp(path, OMCID_CFG_MIBS OMCID_CFG_AUTO_VEIP))
			return -ENOENT;
		int len = snprintf(vendor_path, sizeof vendor_path, "%s/%s", dir, OMCID_CFG_AUTO_VEIP);
		if (len < 0 || (size_t)len >= sizeof vendor_path)
			return -ENAMETOOLONG;
		path = vendor_path;
	}
	FILE *f = fopen(path, "rb");
	if (!f)
		return -errno;
	size_t n = fread(buf, 1, cap, f);
	int err = ferror(f);
	fclose(f);
	if (err || n >= cap)
		return err ? -EIO : -EFBIG;
	buf[n] = 0;
	return (long)n;
}

static long uci(void *user, const char *key, char *out, u32 cap)
{
	if (!strcmp(key, "gpon.onu.persona"))
		return snprintf(out, cap, "technicolor_fga2235");
	if (!strcmp(key, "gpon.onu.ip_host_mac"))
		return snprintf(out, cap, "00:00:5e:00:53:02");
	if (!strcmp(key, "network.lct.device"))
		return snprintf(out, cap, "lct0");
	return -1;
}

static int hwaddr(void *user, const char *name, u8 out[6])
{
	memcpy(out, mac, sizeof mac);
	return 0;
}

static int ll6(void *user, const char *name, u8 out[16])
{
	memcpy(out, link_local, sizeof link_local);
	return 0;
}

static int issue(struct omci_ctx *c, u32 cmd, void *data, u32 size)
{
	u32 *w = data;
	if (cmd == PM_IOC_TR181_COUNTER_GET) {
		assert(size == 2048 && !w[0] && !w[256]);
		/* Framed bytes, aggregate errors and discards are not Ethernet PM counters. */
		w[1] = tx_frames * 100;
		w[3] = rx_frames * 100;
		w[5] = tx_frames;
		w[7] = rx_frames;
		w[8] = w[10] = tx_frames / 5;
		w[9] = w[11] = rx_frames / 8;
	} else if (cmd == PM_IOC_GTC_TOTAL_COUNTER_GET) {
		assert(size == 168);
		w[37] = oversized;
	} else if (cmd == OMCID_IOC_BOSA_RX_STATUS_GET) {
		set_be32((u8 *)data + 4, 1u << 16); /* 0.5 mW */
	} else if (cmd == OMCID_IOC_BOSA_TX_STATUS_GET) {
		set_be16((u8 *)data + 4, 1000);
		set_be16((u8 *)data + 14, 1u << 15); /* 2 mW */
	}
	return 0;
}

static int load_template(struct omci_ctx *c, struct mib *m)
{
	struct omcid_mibfile_res res;
	static char text[65536];
	long n = read_file(NULL, c->run.tmpl_path, text, sizeof text);
	assert(n > 0);
	return omcid_mibfile_load_x(c, m, text, (u32)n, &res, &cfg.xf);
}

static void start(void)
{
	const struct omcid_library *lib = omcid_library_start("build/personas.json", NULL, read_file, NULL, NULL);
	const struct omcid_cfg_io io = { .uci_get = uci };
	const struct omcid_uni_host hooks = { .uci_get = uci, .if_hwaddr = hwaddr, .if_ll6 = ll6 };
	char why[OMCID_LIB_CHECK_WHY_MAX], *args[1 + OMCID_CFG_ARGV_MAX] = { "omcid" };
	struct omcid_opts opts;
	assert(lib->loaded);
	omcid_uni_host_set(&hooks);
	omcid_cfg_resolve(&cfg, 0, &io);
	assert(cfg.prof.base && !strcmp(cfg.prof.base->name, "technicolor_fga2235"));
	while (omcid_library_step())
		;
	assert(lib->loaded && !lib->error[0] && omcid_library_check_tables(lib, why, sizeof why));
	omcid_ident_set(&cfg.id);
	omcid_profile_set(&cfg.prof);
	for (int i = 0; i < cfg.argc; i++)
		args[i + 1] = (char *)cfg.argv[i];
	assert(!omcid_opts_parse(&opts, cfg.argc + 1, args, NULL));
	ctx.mib = &mib;
	ctx.dev_issue = issue;
	ctx.dev_issue_optic = issue;
	ctx.run.tmpl_load = load_template;
	ctx.run.tmpl_path = opts.mib_path;
	ctx.run.lct_port = opts.lct_port;
	ctx.iop_mask = opts.iop_mask;
	omcid_omcc_set(&ctx, cfg.prof.omcc_run);
	omcid_notify_enable(false);
	assert(!omci_api_init_seq(&ctx));
	ctx.portmap.cnt_lport = 1;
	assert(!mib_init_ex(&ctx, &mib) && !mib.copy_failed);
	struct me *lan = mib_me_find(&mib, 11, 0x0401);
	assert(lan && !omcid_me_uploaded(&mib, lan) && mib_me_find(&mib, 329, 0x0401));
	assert(omcid_dyn_pwr_second());
	mib.origin = OMCID_ORIGIN_OLT;
}

static const u8 *request(u8 action, u16 cls, u16 id, const u8 *data, u32 size)
{
	static u16 tci;
	static u8 reply[OMCI_FRAME_MAX];
	u8 frame[OMCI_BASELINE_LEN];
	assert(omci_frame_baseline(frame, ++tci, OMCI_MT_AR | action, cls, id, data, size) == OMCI_BASELINE_LEN);
	assert(msg_handle(&ctx, &mib, frame, sizeof frame, reply, sizeof reply) == OMCI_BASELINE_LEN);
	assert(reply[8] == OMCI_MR_OK);
	return reply + 9;
}

static const u8 *read_attrs(u8 action, u16 cls, u16 id, u16 mask)
{
	u8 data[2];
	set_be16(data, mask);
	const u8 *r = request(action, cls, id, data, sizeof data);
	assert(get_be16(r) == mask);
	return r + 2;
}

static void check_upload(void)
{
	u16 sw[2] = { 0 }, ip = 0, uni = 0, v6 = 0;
	const struct mib_copy_entry *ani = NULL;
	bool ipv4_mac = false, ipv6_mac = false;
	assert(mib.copy_num == 226);
	assert(!memcmp(read_attrs(OMCI_ACT_GET, 256, 0, 0xc000) + 4, (u8[14]){ 0 }, 14));
	for (u32 i = 0; i < mib.copy_num; i++) {
		const struct mib_copy_entry *e = mib_copy_at(&mib, i);
		u16 cls = e->class_id, id = e->instance, mask = e->attr_mask;
		if (cls == 263 && mask == 0xffff)
			ani = e;
		if ((cls == 134 || cls == 347) && mask == 0xc000) {
			assert(!memcmp(e->values + 1, ip_mac, 6));
			assert(!memcmp(read_attrs(OMCI_ACT_GET, cls, id, 0x4000), ip_mac, 6));
			if (cls == 134)
				ipv4_mac = true;
			else
				ipv6_mac = true;
		}
		if (cls == 347 && (mask == 0x1000 || mask == 0x0010)) {
			const u8 *live = read_attrs(OMCI_ACT_GET, cls, id, mask);
			assert(e->nvalues == (mask == 0x1000 ? 16 : 25));
			assert(!memcmp(e->values, (u8[25]){ 0 }, e->nvalues));
			if (mask == 0x1000)
				assert(!memcmp(live, link_local, 16));
			else
				assert(!memcmp(live + 4, mac, 6));
			v6 |= mask;
			continue;
		}
		if (cls == 7 && id < 2)
			sw[id] |= mask;
		else if (cls == 134 && id == 1)
			ip |= mask;
		else if (cls == 264 && id == 0x0401)
			uni |= mask;
		else
			continue;
		assert(!memcmp(read_attrs(OMCI_ACT_GET, cls, id, mask), e->values, e->nvalues));
	}
	assert(sw[0] == 0xfc00 && sw[1] == 0xfc00 && ip == 0xffff && uni == 0xf800 && v6 == 0x1010);
	assert(ipv4_mac && ipv6_mac);
	/* ANI-G reports zero optical levels during upload; Get reads both sensors. */
	assert(ani && !get_be16(ani->values + 11) && !get_be16(ani->values + 17));
	const u8 *levels = read_attrs(OMCI_ACT_GET, 263, ani->instance, 0x0044);
	assert((s16)get_be16(levels) == -1505 && get_be16(levels + 2) == 1505);
}

static void check_set(u16 cls, u16 id, u16 mask, u8 before, u8 after)
{
	u8 data[3] = { 0, 0, after };
	set_be16(data, mask);
	assert(*read_attrs(OMCI_ACT_GET, cls, id, mask) == before);
	request(OMCI_ACT_SET, cls, id, data, sizeof data);
	assert(*read_attrs(OMCI_ACT_GET, cls, id, mask) == after);
}

static void check_ani_pm(void)
{
	/* Recorded control blocks and mask, synthetic traffic. Create can be acknowledged without an instance. */
	u8 ctrl[16] = { 0, 0, 1, 7, 0x80, 1 };
	for (u16 id = 1; id <= 2; id++) {
		ctrl[11] = id == 1 ? 0 : 2;
		request(OMCI_ACT_CREATE, 334, id, ctrl, sizeof ctrl);
		assert(mib_me_find(&mib, 334, id));
		assert(!memcmp(read_attrs(OMCI_ACT_GET_CURRENT, 334, id, 0x89c0), (u8[17]){ 0 }, 17));
	}
	tx_frames += 5;
	rx_frames += 8;
	oversized++;
	const u8 *us = read_attrs(OMCI_ACT_GET_CURRENT, 334, 1, 0x89c0);
	assert(get_be32(us + 1) == 5 && !memcmp(us + 5, (u8[12]){ 0 }, 12));
	const u8 *ds = read_attrs(OMCI_ACT_GET_CURRENT, 334, 2, 0x89c0);
	assert(get_be32(ds + 1) == 8 && !memcmp(ds + 5, (u8[8]){ 0 }, 8) && get_be32(ds + 13) == 1);
	for (u16 id = 1; id <= 2; id++)
		assert(!memcmp(read_attrs(OMCI_ACT_GET_CURRENT, 334, id, 0x3600), (u8[16]){ 0 }, 16));
	assert(get_be32(read_attrs(OMCI_ACT_GET, 334, 2, 0x89c0) + 1) == 0);
	assert(!omcid_pm_interval_end(&ctx, &mib, 1));
	assert(get_be32(read_attrs(OMCI_ACT_GET, 334, 2, 0x89c0) + 1) == 8);
	assert(get_be32(read_attrs(OMCI_ACT_GET_CURRENT, 334, 2, 0x89c0) + 1) == 0);
	ctrl[5] = 2;
	request(OMCI_ACT_CREATE, 334, 3, ctrl, sizeof ctrl);
	assert(!mib_me_find(&mib, 334, 3));
}

int main(void)
{
	start();
	check_upload();
	check_set(134, 1, 0x8000, 0, 1);
	check_set(264, 0x0401, 0x4000, 0, 1);
	for (u16 id = 0x8000; id <= 0x800e; id += 2)
		check_set(278, id, 0x2000, 1, 2);
	assert(!omcid_present_refusals());
	check_ani_pm();
	puts("FGA2235: OK");
	return 0;
}
