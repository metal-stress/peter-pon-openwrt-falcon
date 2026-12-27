// SPDX-License-Identifier: GPL-2.0-only
#include "omcid_reload.h"
#include "omcid_uni.h"
#include "profile_fields.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static const char *key, *option, *clientid;
static unsigned reads;
/* IANA's documentation range, not addresses from a module. */
static u8 host[6] = { 0, 0, 0x5e, 0, 0x53, 1 };
static const u8 custom[6] = { 0, 0, 0x5e, 0, 0x53, 0xab };
static struct omcid_cfg active, next;
static struct mib mib;

static long get(void *user, const char *path, char *out, u32 cap)
{
	const char *s = NULL;
	if (!strcmp(path, key)) {
		reads++;
		s = option;
	} else if (!strcmp(path, "network.host6.clientid")) {
		s = clientid;
	}
	return s ? snprintf(out, cap, "%s", s) : -1;
}

static int hwaddr(void *user, const char *name, u8 mac[6])
{
	assert(!strcmp(name, "host"));
	memcpy(mac, host, 6);
	return 0;
}

static const struct omcid_cfg_io io = { .uci_get = get };

static void resolve(const char *value, unsigned rereg, unsigned refused)
{
	const struct omcid_opts opts = { 0 };
	struct omcid_rl_plan plan;
	option = value;
	reads = 0;
	omcid_cfg_resolve(&next, 0, &io);
	assert(reads == 1);
	omcid_rl_plan(&plan, &active, &opts, &next, &opts);
	assert(plan.n == rereg && plan.nref == refused);
	if (rereg)
		assert(!strcmp(plan.rereg[0], "ip_host_mac"));
	if (refused)
		assert(!strcmp(plan.ref[0].key, "ip_host_mac"));
}

static void check(const u8 expected[6])
{
	struct me v4 = { .class_id = 134, .instance = 1 }, v6 = { .class_id = 347, .instance = 2 };
	u8 filter[6];
	reads = 0;
	omcid_uni_refresh_me(NULL, &mib, &v4);
	omcid_uni_refresh_me(NULL, &mib, &v6);
	assert(omcid_iphost_mac(filter) == 0);
	assert(!reads);
	assert(!memcmp(v4.data + 1, expected, 6) && !memcmp(v6.data + 1, expected, 6));
	assert(!memcmp(filter, expected, 6));
	if (clientid)
		assert(!strcmp((char *)v6.data + 168, clientid));
	else
		assert(!memcmp(v6.data + 172, host, 6));
}

int main(void)
{
	const struct omcid_uni_host hooks = { .uci_get = get, .if_hwaddr = hwaddr };
	/* Supply the override through the same per-unit option the identity page edits. */
	const struct profile_field *field = profile_field_find("hardware.iphost_mac");
	assert(field && profile_field_tabled(field) && !field->exported);
	key = field->uci;
	omcid_uni_host_set(&hooks);
	mib.iphost_bound = true;
	mib.iphost = 1;
	omcid_cfg_resolve(&active, 0, &io);
	omcid_ident_set(&active.id);
	resolve("invalid", 0, 1);
	resolve("01:00:5e:00:53:ab", 0, 1);
	resolve("00:00:00:00:00:00", 0, 1);
	resolve("00:00:5e:00:53:ab                                                invalid", 0, 1);
	resolve("  ", 0, 0);
	resolve(" 00:00:5e:00:53:ab ", 1, 0);
	check(host); /* the candidate has not been adopted */
	omcid_cfg_copy(&active, &next);
	check(custom);
	resolve("ff:ff:ff:ff:ff:ff", 1, 1);
	check(custom);
	resolve("00:00:5E:00:53:AB", 0, 0);
	resolve("00:00:5e:00:53:ab ", 0, 0);
	resolve("00:00:5e:00:53:cd", 1, 0);
	host[5]++;
	check(custom); /* an uncommitted change must not affect reads or the filter */
	clientid = "existing-client";
	check(custom);
	clientid = NULL;
	omcid_cfg_resolve_fallback(&next, 0, &io);
	omcid_cfg_copy(&active, &next);
	check(host);
	omcid_cfg_resolve(&next, OMCID_OPT_P, &io);
	omcid_ident_set(NULL);
	check(host);
	omcid_ident_set(&active.id);
	host[5]++;
	check(host);
	resolve("00:00:5e:00:53:ab", 1, 0);
	omcid_cfg_copy(&active, &next);
	resolve("", 1, 0);
	omcid_cfg_copy(&active, &next);
	check(host);
	omcid_uni_host_set(NULL);
	u8 missing[6] = { 1 };
	assert(omcid_iphost_mac(missing) == -1 && !memcmp(missing, (u8[6]){ 0 }, sizeof missing));
	puts("IP host MAC: OK");
	return 0;
}
