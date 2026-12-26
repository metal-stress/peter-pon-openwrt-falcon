// SPDX-License-Identifier: GPL-2.0-only
/*
 * ponfigurator: languages built into the release's firmware file (langfw.h: the rules).
 */
#include "langfw.h"
#include "lang.h"
#include "fw.h"
#include "bar.h"
#include "priv.h"
#include "omng_status.h"
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#endif

/* include/image.mk Image/mkfs/erofs + target/linux/lantiq/image/falcon.mk (kernel 6.18): EROFSCOMP, -C$(EROFS_PCLUSTERSIZE),
 * --max-extent-bytes, EROFSOPT (-T$(SOURCE_DATE_EPOCH) --ignore-mtime, -x-1); -b4096 = the default block size of the build host
 * (its page size); --tar=f because the tree is a tar stream here, which reproduces the build's directory-input image exactly.
 * mkfs() adds -T and --order-hints (the build's boot order list resolved for the tree being packed: order_hints, fw_tree.c). */
static const char *const mkfs_opts[] = {
	"-zlzma,level=109,dictsize=524288", "-C524288", "--max-extent-bytes=4194304",
	"-Efragments,dedupe,ztailpacking,force-inode-compact", "-Uclear", "--all-root", "--ignore-mtime", "-x-1", "-b4096", "--quiet", "--tar=f", NULL,
};

/* the work folder's files */
enum { W_IN, W_ORDER, W_IMG, W_TAR, W_N };
static const char *const W_NAME[W_N] = { "in.tar", "order", "img.erofs", "out.tar" };

struct work {
	char dir[600];
	char path[W_N][640];
};

static void work_clean(struct work *w)
{
	if (!w->dir[0])
		return;
	priv_drop(w->dir);
	w->dir[0] = 0;
}

#define FULL_DISK "a temporary file could not be written or read (is there room in the system's temporary folder?)"

/* the EROFS image of the tree, its files packed in the image build's order (falcon.mk Image/mkfs/erofs: erofs_order_resolve.py's
 * list, then mkfs.erofs --order-hints) */
static int mkfs(struct work *w, struct tree *t, uint64_t epoch, const struct buf *order, struct buf *img, char *err, size_t errlen)
{
	struct buf b = { 0 };
	char tflag[32], oflag[700];
	const char *args[32];
	size_t n = 0;
	int k = tar_write_tree(t, epoch, &b, err, errlen);
	if (!k && (k = write_file(w->path[W_IN], b.p, b.n)))
		snprintf(err, errlen, FULL_DISK);
	buf_free(&b);
	if (!k && !(k = order_hints(t, order, &b, err, errlen)) && (k = write_file(w->path[W_ORDER], b.p, b.n)))
		snprintf(err, errlen, FULL_DISK);
	buf_free(&b);
	if (k)
		return -1;
	snprintf(tflag, sizeof tflag, "-T%llu", (unsigned long long)epoch);
	snprintf(oflag, sizeof oflag, "--order-hints=%s", w->path[W_ORDER]);
	args[n++] = FW_CHILD_MKFS;
	args[n++] = w->dir;
	for (size_t i = 0; mkfs_opts[i]; i++)
		args[n++] = mkfs_opts[i];
	args[n++] = tflag;
	args[n++] = oflag;
	args[n++] = w->path[W_IMG];
	args[n++] = w->path[W_IN];
	args[n] = NULL;
	remove_path(w->path[W_IMG]);
	if (fw_child_run(args, err, errlen))
		return -1;
	if (read_file(w->path[W_IMG], img, (size_t)64 << 20)) {
		snprintf(err, errlen, FULL_DISK);
		return -1;
	}
	return 0;
}

/* the canonical tar (its times 0) of an EROFS image */
static int unpack(struct work *w, const uint8_t *img, size_t n, struct buf *tar, char *err, size_t errlen)
{
	const char *args[] = { FW_CHILD_READ, w->dir, w->path[W_IMG], w->path[W_TAR], NULL };
	if (write_file(w->path[W_IMG], img, n)) {
		snprintf(err, errlen, FULL_DISK);
		return -1;
	}
	if (fw_child_run(args, err, errlen))
		return -1;
	if (read_file(w->path[W_TAR], tar, (size_t)256 << 20)) {
		snprintf(err, errlen, FULL_DISK);
		return -1;
	}
	return 0;
}

bool langfw_offered(const struct release *r, const char *code)
{
	return release_lists(r, LANGFW_DATA) && lang_offered(r, code);
}

void langfw_list_json(const struct release *r, struct buf *out)
{
	if (release_lists(r, LANGFW_DATA))
		lang_list_json(r, out);
	else
		buf_adds(out, "[]");
}

void langfw_free(struct langfw *f)
{
	buf_free(&f->img);
	memset(f, 0, sizeof *f);
}

/* what each code of the list names, in the payload: how many, or -1 (err) */
static int choose(struct release *r, struct payload *pl, const char *list, struct lang **l, struct langfw *out, char *err,
		  size_t errlen)
{
	int n = 0;
	char code[16];
	while (n < LANGS_MAX && lang_next(&list, code, sizeof code)) {
		if (!langfw_offered(r, code) || !(l[n] = payload_lang(pl, code))) {
			snprintf(err, errlen, "Peter-Pon %s has no language '%s'", r->label, code);
			return -1;
		}
		for (int i = 0; i < n; i++)
			if (l[i] == l[n]) {
				snprintf(err, errlen, "the language %s is named twice", code);
				return -1;
			}
		size_t a = strlen(out->name);
		snprintf(out->name + a, sizeof out->name - a, "-%s", code);
		lang_put(out->codes, sizeof out->codes, code);
		n++;
	}
	lang_names(out->codes, out->langs, sizeof out->langs);
	if (!n)
		snprintf(err, errlen, "no language was named");
	return n ? n : -1;
}

int langfw_build(struct release *r, const char *list, const char *pages, const struct progress *p, struct langfw *out, char *err,
		 size_t errlen)
{
	struct buf data = { 0 }, orig = { 0 }, tar = { 0 }, img = { 0 }, want = { 0 };
	struct payload pl = { 0 };
	struct lang *langs[LANGS_MAX], english = { .name = "English", .key = PAGES_ENGLISH }, *opens = NULL;
	struct tree t = { 0 };
	struct fwimage fw, made;
	struct work w = { 0 };
	char words[400], why[900] = "";
	size_t left, over;
	uint8_t h[32];
	int rc = RC_REFUSED, n;
	memset(out, 0, sizeof *out);
	if (!release_lists(r, LANGFW_DATA)) {
		snprintf(err, errlen, "Peter-Pon %s has no language data for its firmware file", r->label);
		return RC_REFUSED;
	}

	/* the release's language data and firmware, each proven, and one belongs to the other */
	if (release_get(r, LANGFW_DATA, &data, err, errlen) || payload_parse(&data, &pl, err, errlen) ||
	    release_get(r, r->image, &orig, err, errlen))
		goto out;
	if (orig.n != pl.image_size || strcmp(pl.image_sha256, r->image_sha256)) {
		snprintf(err, errlen, "the release's language data belongs to another firmware file");
		goto out;
	}
	snprintf(out->name, sizeof out->name, "peter-pon-%s", r->label);
	if ((n = choose(r, &pl, list, langs, out, err, errlen)) < 0 || fw_parse(orig.p, orig.n, &fw, err, errlen))
		goto out;
	snprintf(out->name + strlen(out->name), sizeof out->name - strlen(out->name), "-sysupgrade.bin");
	for (int i = 0; pages && i < n; i++)
		if (!strcmp(langs[i]->code, pages))
			opens = langs[i];
	if (pages && !strcmp(pages, PAGES_ENGLISH))
		opens = &english;

	rc = RC_FAIL;
	snprintf(words, sizeof words, N_("Building %s into the firmware file"), out->langs);
	progress_say(p, "building %s into the firmware file", out->langs);
	bar_prepare("Checking that this computer rebuilds the release's firmware");
	if (priv_dir(w.dir, sizeof w.dir)) {
		w.dir[0] = 0;
		snprintf(err, errlen, "no private folder could be made in the system's temporary folder");
		goto out;
	}
	priv_file(w.dir, "said");                           /* (fw_spawn.c's) */
	for (int i = 0; i < W_N; i++) {
		priv_file(w.dir, W_NAME[i]);
		snprintf(w.path[i], sizeof w.path[i], "%s/%s", w.dir, W_NAME[i]);
	}

	/* the release's own file system, rebuilt */
	if (unpack(&w, fw.p + fw.kernel_len, fw.rootfs_len, &tar, why, sizeof why) || tar_read_tree(tar.p, tar.n, &t, why, sizeof why) ||
	    mkfs(&w, &t, fw.build_time, &pl.order, &img, why, sizeof why))
		goto failed;
	if (img.n != fw.rootfs_len || memcmp(img.p, fw.p + fw.kernel_len, img.n)) {
		snprintf(why, sizeof why, "it does not rebuild the release's firmware byte for byte");
		goto failed;
	}

	/* the languages added, built the same way */
	bar_prepare(words);
	if (apply_langs(&t, langs, (size_t)n, opens, why, sizeof why) || mkfs(&w, &t, fw.build_time, &pl.order, &img, why, sizeof why))
		goto failed;
	if ((over = fw_over_kb(fw.kernel_len, img.n, &left))) {
		snprintf(err, errlen, "With %s the firmware is %zu KB too large for this module. Choose fewer languages. Nothing was written.",
			 out->langs, over);
		rc = RC_REFUSED;
		goto out;
	}

	/* read back, then the file put together, and taken apart again */
	bar_prepare("Checking the new firmware file");
	if (unpack(&w, img.p, img.n, &tar, why, sizeof why) || tar_write_tree(&t, 0, &want, why, sizeof why))
		goto failed;
	if (tar.n != want.n || memcmp(tar.p, want.p, want.n)) {
		snprintf(why, sizeof why, "the new file system does not read back as intended");
		goto failed;
	}
	fw_assemble(&fw, img.p, img.n, &out->img);
	if (fw_parse(out->img.p, out->img.n, &made, why, sizeof why))
		goto failed;
	if (made.kernel_len != fw.kernel_len || memcmp(made.p, fw.p, fw.kernel_len) || made.rootfs_len != img.n ||
	    memcmp(made.p + made.kernel_len, img.p, img.n) || made.meta_len != fw.meta_len ||
	    memcmp(made.p + made.meta_off, fw.p + fw.meta_off, fw.meta_len) || made.build_time != fw.build_time) {
		snprintf(why, sizeof why, "the new firmware file is not laid out as intended");
		goto failed;
	}
	md5_hex(out->img.p, out->img.n, out->md5);
	sha256_raw(out->img.p, out->img.n, h);
	hex_of(h, 32, out->sha256);
	out->blocks_left = (unsigned)left;
	rc = RC_OK;
	goto out;
failed:
	snprintf(err, errlen, "a language cannot be built into the firmware file on this computer: %s", why);
out:
	work_clean(&w);
	tree_free(&t);
	payload_free(&pl);
	buf_free(&data);
	buf_free(&orig);
	buf_free(&tar);
	buf_free(&img);
	buf_free(&want);
	if (rc)
		langfw_free(out);
	return rc;
}

static int name_it(const char *from, const char *to)
{
#ifdef _WIN32
	return MoveFileExA(from, to, MOVEFILE_WRITE_THROUGH) ? 0 : -1;
#else
	return rename(from, to);
#endif
}

static void put(struct buf *b, const char *key, const char *s)
{
	char t[4800];
	strbuf sb;
	sb_init(&sb, t, sizeof t);
	omng_json_str(&sb, s);
	buf_printf(b, ",\"%s\":", key);
	buf_add(b, t, sb_ok(&sb) ? sb.len : 0);
}

int engine_firmware(const char *release, const char *given, const char *file, const struct progress *p, struct buf *result,
		    char *err, size_t errlen)
{
	static struct release rel;
	struct langfw f = { 0 };
	struct buf back = { 0 };
	char part[1300] = "", pages[16] = "";
	const char *rest = given;
	lang_next(&rest, pages, sizeof pages);
	bool english = !strcmp(pages, PAGES_ENGLISH_ARG);
	progress_say(p, "opening the release %s", release);
	int rc = release_open(release, &rel, err, errlen);
	if (!rc)
		progress_say(p, "  release %s. %s", rel.label, release_signature_words(rel.signature));
	if (!rc)
		rc = langfw_build(&rel, english ? rest : given, english ? PAGES_ENGLISH : pages, p, &f, err, errlen);
	if (rc)
		goto out;
	/* under another name until it reads back; a file that is there is never written over */
	if (!file || !*file)
		file = f.name;
	rc = RC_REFUSED;
	if (read_file(file, &back, 0) != -1 || path_is_dir(file)) {
		snprintf(err, errlen, "%s is there already. Give another name", file);
		goto out;
	}
	if ((size_t)snprintf(part, sizeof part, "%s.part", file) >= sizeof part) {
		part[0] = 0;
		snprintf(err, errlen, "the file's name is too long");
		goto out;
	}
	rc = RC_FAIL;
	if (write_file(part, f.img.p, f.img.n) || read_file(part, &back, f.img.n) || back.n != f.img.n || memcmp(back.p, f.img.p, back.n)) {
		snprintf(err, errlen, "%s could not be written", file);
		goto out;
	}
	if (bar_stopping())
		goto out;
	if (name_it(part, file)) {
		snprintf(err, errlen, "%s could not be given its name", file);
		goto out;
	}
	part[0] = 0;
	rc = RC_OK;
	buf_reset(result);
	buf_adds(result, "{\"schema\":\"" PONF_SCHEMA "\",\"document\":\"firmware\"");
	put(result, "release", rel.label);
	put(result, "languages", f.langs);
	put(result, "file", file);
	buf_printf(result, ",\"size\":%zu,\"md5\":\"%s\",\"sha256\":\"%s\",\"settings_kb\":%u", f.img.n, f.md5, f.sha256, f.blocks_left * 64);
	put(result, "made", rel.signature == REL_SIGNED ? N_("Made on this computer from the signed release. The file itself is not signed.")
	    : N_("Made on this computer from a release that is not signed."));
	put(result, "next", LANGFW_NEXT);
	buf_adds(result, "}\n");
out:
	if (rc && bar_stopping()) {
		rc = RC_FAIL;
		snprintf(err, errlen, "Stopped. No file was written.");
	}
	if (part[0])
		remove_path(part);
	buf_free(&back);
	langfw_free(&f);
	release_close(&rel);
	return rc;
}
