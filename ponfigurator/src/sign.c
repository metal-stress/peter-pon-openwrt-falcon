// SPDX-License-Identifier: GPL-2.0-only
/*
 * ponfigurator: signatures (sign.h). A key or signature file is a comment line, then the base64 of "Ed", an 8-byte key number and
 * the key (32 bytes) or the signature (64).
 */
#include "sign.h"
#include "keys.h"                          /* KEYS[]: each public key's base64 line */
#include <string.h>

/* the Ed25519 of port/libssh2_ed25519.c (dropbear's curve25519.c): 0 = it fits */
int dropbear_ed25519_verify(const unsigned char *m, unsigned long mlen, const unsigned char *s, unsigned long slen, const unsigned char *pk);

#define HEAD 10u                           /* "Ed" and the key's number */

/* the base64 of exactly n bytes, padded, and then the end of the line: true */
static bool b64(const char *s, uint8_t *out, size_t n)
{
	static const char A[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	uint32_t v = 0;
	unsigned bits = 0;
	size_t k = 0, len = 0;
	for (; *s && *s != '=' && *s != '\r' && *s != '\n'; s++, len++) {
		const char *p = strchr(A, *s);
		if (!p || k == n)
			return false;
		v = v << 6 | (uint32_t)(p - A);
		bits += 6;
		if (bits >= 8) {
			bits -= 8;
			out[k++] = (uint8_t)(v >> bits);
			v &= (1u << bits) - 1;
		}
	}
	for (; *s == '='; s++)
		len++;
	return k == n && !v && len % 4 == 0 && (!*s || *s == '\r' || *s == '\n');
}

int sign_check(const void *msg, size_t n, const struct buf *sig)
{
	uint8_t s[HEAD + 64], key[HEAD + 32];
	const char *l = strchr(buf_str(sig), '\n');
	if (strncmp(buf_str(sig), "untrusted comment: ", 19) || !l || !b64(l + 1, s, sizeof s) || memcmp(s, "Ed", 2))
		return SIGN_CHANGED;
	for (size_t i = 0; i < sizeof KEYS / sizeof KEYS[0]; i++)
		if (b64(KEYS[i], key, sizeof key) && !memcmp(key, s, HEAD))
			return dropbear_ed25519_verify(msg ? msg : "", (unsigned long)n, s + HEAD, 64, key + HEAD) ? SIGN_CHANGED : SIGN_OURS;
	return SIGN_KEY_UNKNOWN;
}
