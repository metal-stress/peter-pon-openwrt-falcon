// SPDX-License-Identifier: GPL-2.0-only
/*
 * ponfigurator: the release's language data (langfw.h LANGFW_DATA), made by tools/mkpayload.py when the release is packed. A
 * ustar archive, not compressed: the release archive compresses it, together with the same files in the language packages.
 *     release                     image_size=, image_sha256=   (the ONE firmware file it belongs to)
 *     order                       the release's file order: erofs_order_resolve.py's list for its root, the @rest block left as
 *                                 the line "@rest" (one image path per line; order_hints in fw_tree.c expands it)
 *     langs/<code>/meta           code=, name=, key= (luci.languages option), package=
 *     langs/<code>/installed      the package's lib/apk/db/installed entry, as the real apk wrote it
 *     langs/<code>/scripts.tar    its lib/apk/db/scripts.tar entries (raw blocks), post-install removed
 *     langs/<code>/root/...       its paths, as the real apk installed them (modes, owners, contents)
 */
#include "fw.h"
#include <string.h>
#include <stdlib.h>

/* KEY= of a meta file, NULL when it is not there or not a plain word or name (these go into a shell script and a path) */
static char *kv(const struct node *nd, const char *key)
{
	char v[200];

	if (!nd || !kv_get((const char *)nd->data, key, v, sizeof(v)) || !v[0] || strpbrk(v, "'\\\"$`"))
		return NULL;
	return xstrdup(v);
}

static bool code_ok(const char *c)
{
	return c && strlen(c) <= 11 && strspn(c, "abcdefghijklmnopqrstuvwxyz-_") == strlen(c);
}

static int damaged(char *err, size_t errlen, const char *what)
{
	snprintf(err, errlen, "the release's language data is damaged (%s)", what);
	return -1;
}

int payload_parse(const struct buf *tar, struct payload *pl, char *err, size_t errlen)
{
	struct tree t = { 0 };
	struct node *rel;
	char *size = NULL;
	size_t i, k;
	int rc = -1;

	memset(pl, 0, sizeof(*pl));
	if (tar_read_tree(tar->p, tar->n, &t, err, errlen))
		goto out;
	/* (a file's text ends with its last byte: a NUL after it, for kv_get) */
	for (i = 0; i < t.n; i++)
		if (node_is(&t.v[i], NODE_REG)) {
			t.v[i].data = xrealloc(t.v[i].data, (size_t)t.v[i].size + 1);
			t.v[i].data[t.v[i].size] = 0;
		}
	rel = tree_get(&t, "release");
	size = kv(rel, "image_size");
	pl->image_sha256 = kv(rel, "image_sha256");
	if (!pl->image_sha256 || !size) {
		damaged(err, errlen, "it names no firmware");
		goto out;
	}
	pl->image_size = strtoull(size, NULL, 10);
	rel = tree_get(&t, "order");
	if (!rel || !rel->size) {
		damaged(err, errlen, "no file order");
		goto out;
	}
	buf_add(&pl->order, rel->data, (size_t)rel->size);
	for (i = 0; i < t.n; i++) {
		struct node *nd = &t.v[i];
		size_t pn = strlen(nd->path);
		struct lang *l;
		char pre[64];

		if (pn < 12 || strncmp(nd->path, "langs/", 6) || strcmp(nd->path + pn - 5, "/meta"))
			continue;
		pl->langs = xrealloc(pl->langs, (pl->nlangs + 1) * sizeof(*pl->langs));
		l = &pl->langs[pl->nlangs++];
		memset(l, 0, sizeof(*l));
		l->code = kv(nd, "code");
		l->name = kv(nd, "name");
		l->key = kv(nd, "key");
		l->package = kv(nd, "package");
		snprintf(pre, sizeof(pre), "langs/%s/", l->code ? l->code : "");
		if (!code_ok(l->code) || !code_ok(l->key) || !l->name || !l->package || strncmp(nd->path, pre, strlen(pre))) {
			damaged(err, errlen, nd->path);
			goto out;
		}
		for (k = 0; k < t.n; k++) {
			struct node *s = &t.v[k], *d;
			const char *rest;

			if (strncmp(s->path, pre, strlen(pre)))
				continue;
			rest = s->path + strlen(pre);
			if (!strcmp(rest, "installed"))
				buf_add(&l->stanza, s->data, (size_t)s->size);
			else if (!strcmp(rest, "scripts.tar"))
				buf_add(&l->scripts, s->data, (size_t)s->size);
			else if (!strncmp(rest, "root/", 5)) {
				d = tree_add(&l->files, rest + 5, s->mode);
				d->uid = s->uid;
				d->gid = s->gid;
				d->size = s->size;
				d->data = s->data;	/* (the contents move) */
				d->link = s->link;
				s->data = NULL;
				s->link = NULL;
				s->size = 0;
			}
		}
		if (!l->stanza.n || !l->files.n) {
			damaged(err, errlen, l->code);
			goto out;
		}
	}
	rc = pl->nlangs ? 0 : damaged(err, errlen, "no languages");
out:
	free(size);
	tree_free(&t);
	if (rc)
		payload_free(pl);
	return rc;
}

struct lang *payload_lang(struct payload *pl, const char *code)
{
	size_t i;

	for (i = 0; i < pl->nlangs; i++)
		if (!strcmp(pl->langs[i].code, code))
			return &pl->langs[i];
	return NULL;
}

void payload_free(struct payload *pl)
{
	size_t i;

	for (i = 0; i < pl->nlangs; i++) {
		struct lang *l = &pl->langs[i];

		free(l->code);
		free(l->name);
		free(l->key);
		free(l->package);
		tree_free(&l->files);
		buf_free(&l->stanza);
		buf_free(&l->scripts);
	}
	free(pl->langs);
	free(pl->image_sha256);
	buf_free(&pl->order);
	memset(pl, 0, sizeof(*pl));
}
