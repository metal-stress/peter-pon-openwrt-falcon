// SPDX-License-Identifier: GPL-2.0-only
#include "omcid_cli.h"
#include "omcid_vlan.h"
#include "gpon_keys.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static struct omci_ctx ctx;
static u32 sce[44], fail, writes;
static bool line_up;

static int issue(struct omci_ctx *c, u32 cmd, void *data, u32 size)
{
	assert(cmd != OMCID_IOC_GPE_AGING_TIME_SET);
	if (cmd == OMCID_IOC_ONU_LINE_ENABLE_GET)
		*(u32 *)data = line_up;
	if (cmd == OMCID_IOC_ONU_LINE_ENABLE_SET)
		line_up = *(u32 *)data != 0;
	if (cmd == OMCID_IOC_GPE_SCE_CONSTANTS_SET)
		writes++;
	if (cmd == fail)
		return -1;
	if (cmd == OMCID_IOC_GPE_SCE_CONSTANTS_GET || cmd == OMCID_IOC_GPE_SCE_CONSTANTS_SET) {
		assert(size == sizeof sce);
		if (cmd == OMCID_IOC_GPE_SCE_CONSTANTS_GET)
			memcpy(data, sce, size);
		else
			memcpy(sce, data, size);
	}
	return 0;
}

static int ims(u32 set, u32 clear)
{
	char request[64], reply[128];
	strbuf sb;
	int rc;
	sb_init(&sb, reply, sizeof reply);
	snprintf(request, sizeof request, "ims %u %u", set, clear);
	omcid_cli_request(&ctx, NULL, request, (u32)strlen(request), &sb);
	assert(sscanf(reply, "errorcode=%d", &rc) == 1);
	return rc;
}

int main(void)
{
	const struct gpon_key_bit *bit = GK_IOP_BITS;
	while (bit->bit && strcmp(bit->word, "lrn_full_fwd"))
		bit++;
	assert(bit->bit);
	ctx.dev_issue = issue;
	ctx.iop_mask = bit->bit;
	ctx.omcc_mask = 0x100;
	sce[18] = 0x8100000a;
	assert(!omci_api_start(&ctx) && line_up);
	assert(sce[25] == 1 && sce[24] == 0 && sce[20] == 1);

	/* A re-registration can reuse the live engine. Neither another switch nor the old aging bit opts in. */
	ctx.iop_mask = 0x60;
	assert(!omci_api_start(&ctx) && sce[25] == 0);
	assert(!omci_api_sce_forwarding(&ctx, 1, OMCID_SCE_KEEP));
	assert(sce[24] == 1 && sce[25] == 0);
	u32 saved[44];
	memcpy(saved, sce, sizeof saved);
	assert(!ims(bit->bit, 0));
	saved[25] = 1;
	assert(!memcmp(saved, sce, sizeof saved) && ctx.iop_mask == (0x60 | bit->bit));
	assert(!omci_api_sce_forwarding(&ctx, 1, OMCID_SCE_KEEP) && sce[25] == 1);
	sce[25] = 0;
	assert(!omci_api_start_resume(&ctx) && sce[25] == 1);

	u32 before = writes;
	fail = OMCID_IOC_GPE_SCE_CONSTANTS_GET;
	assert(ims(0, bit->bit) != 0 && writes == before);
	fail = OMCID_IOC_GPE_SCE_CONSTANTS_SET;
	assert(ims(0, bit->bit) != 0 && (ctx.iop_mask & bit->bit) && sce[25] == 1);
	fail = 0;
	assert(!ims(0, bit->bit) && ctx.iop_mask == 0x60 && sce[25] == 0);
	assert(sce[18] == 0x8100000a);
	puts("Forwarding with a full MAC table: OK");
	return 0;
}
