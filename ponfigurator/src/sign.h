/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * ponfigurator: a signature in usign's form (OpenWrt's; Ed25519, signify's text) against the public keys the firmware ships, which
 * the build takes from the firmware's own source (build/gen/keys.h). It informs: nothing here refuses anything.
 */
#ifndef PONF_SIGN_H
#define PONF_SIGN_H

#include "ponf.h"

enum {
	SIGN_OURS,                  /* made with one of the project's keys, over exactly these bytes */
	SIGN_CHANGED,               /* it does not fit these bytes, or is no signature at all */
	SIGN_KEY_UNKNOWN,           /* made with a key this program does not have */
};
int sign_check(const void *msg, size_t n, const struct buf *sig);

#endif
