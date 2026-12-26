/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * ponfigurator: a firmware file taken apart and put together again (langfw.c builds a language into it with these).
 *
 * The program never extracts a file system onto the computer's disk: a tree lives in memory (struct tree), travels between
 * processes as a CANONICAL tar file (fw_tar.c: one byte stream per tree, so two trees are equal iff their tar files are), and
 * becomes an EROFS image only inside erofs-utils' own mkfs main, run in a child process of this program.
 * Every function that can fail gives 0, or -1 with the reason in err.
 */
#ifndef PONF_FW_H
#define PONF_FW_H

#include "ponf.h"

/* ---- trees (fw_tree.c) ---- */
struct node {
	char *path;        /* relative, no leading or trailing '/'; the root is "" */
	uint32_t mode;     /* st_mode as Linux has it: type (NODE_*) + permission bits */
	uint32_t uid, gid;
	uint8_t *data;     /* regular file contents (owned) */
	uint64_t size;
	char *link;        /* symlink target */
};
#define NODE_FMT 0170000u
#define NODE_REG 0100000u
#define NODE_DIR 0040000u
#define NODE_LNK 0120000u
#define node_is(nd, type) (((nd)->mode & NODE_FMT) == (type))
struct tree {
	struct node *v;
	size_t n, cap;
	bool sorted;
};
int path_cmp(const char *a, const char *b);   /* the canonical order: depth-first, siblings by bytes */
void tree_sort(struct tree *t);
struct node *tree_get(struct tree *t, const char *path);
struct node *tree_add(struct tree *t, const char *path, uint32_t mode);  /* new node; the caller fills it */
void tree_free(struct tree *t);
/* the `mkfs.erofs --order-hints` list for tree t, as the image build's erofs_order_resolve.py makes it: ORDER is the release's
 * resolved list with its @rest block unexpanded (the payload's "order"); each named path must be a regular file of t, and @rest
 * becomes every other regular file of t in the resolver's walk order. Lines are written as the tar stream names the files
 * ("./usr/..."): mkfs --tar=f matches a hint against that name */
int order_hints(struct tree *t, const struct buf *order, struct buf *out, char *err, size_t errlen);

/* ---- tar (fw_tar.c) ---- */
/* the canonical stream: preorder, siblings by bytes, ustar headers with fixed fields, mtime = the image's build time */
int tar_write_tree(struct tree *t, uint64_t mtime, struct buf *out, char *err, size_t errlen);
/* parse a ustar stream (ours, Python's tarfile USTAR) into a tree; directories' trailing '/' and "./" dropped */
int tar_read_tree(const uint8_t *p, size_t n, struct tree *t, char *err, size_t errlen);
void buf_zeros(struct buf *b, size_t n);

/* ---- EROFS through erofs-utils, in a child process of this program (fw_erofs.c, fw_spawn.c) ---- */
#define FW_CHILD "--x-fw-"          /* argv[1] of such a child begins with this */
#define FW_CHILD_MKFS FW_CHILD "mkfs"  /* … WORKDIR ARGS…: mkfs.erofs with ARGS */
#define FW_CHILD_READ FW_CHILD "read"  /* … WORKDIR IMAGE TAR: the image's canonical tar (mtime 0) */
/* main() calls it before anything else when argv[1] begins with FW_CHILD: its exit code */
int fw_child_main(int argc, char **argv);
/* run this program with args (NULL-terminated; args[1] = the work folder, which gets the child's messages): 0, or -1 with the
 * child's last message in err. Ended at once when the user stops the run (bar.h) */
int fw_child_run(const char *const *args, char *err, size_t errlen);

/* ---- the sysupgrade image (fw_image.c) ---- */
struct fwimage {
	const uint8_t *p;          /* the whole file (the caller's bytes) */
	size_t n;
	size_t kernel_len;         /* uImage header + data = the rootfs offset */
	size_t rootfs_len;         /* EROFS blocks << blkszbits */
	/* (n: without a signature) */
	size_t meta_off, meta_len; /* the fwtool metadata block (8-byte header + JSON), before the 16-byte trailer */
	uint64_t build_time;       /* the EROFS superblock's build time (mkfs -T) */
};
int fw_parse(const uint8_t *p, size_t n, struct fwimage *fw, char *err, size_t errlen);
void fw_assemble(const struct fwimage *in, const uint8_t *rootfs, size_t rootfs_len, struct buf *out);
/* the flash rules: the build's check-size (IMAGE_SIZE 7424k: image 0, the smallest slot of every layout the firmware runs in), and
 * at least 5 erase blocks left for the settings in it */
#define SLOT_IMAGE0 (7424u * 1024u)
#define ERASE_BLOCK (64u * 1024u)
#define MIN_OVERLAY_BLOCKS 5
/* how many KB it is too large (the reserve for the settings included; its padding never reaches past that), 0: it fits */
size_t fw_over_kb(size_t kernel_len, size_t rootfs_len, size_t *free_blocks);

/* ---- the release's language data (fw_payload.c) ---- */
struct lang {
	char *code, *name, *package;
	char *key;                  /* its luci.languages option (what LuCI stores in luci.main.lang) */
	struct tree files;          /* the package's paths, as the real apk installs them */
	struct buf stanza;          /* its lib/apk/db/installed entry */
	struct buf scripts;         /* its lib/apk/db/scripts.tar entries (raw 512-byte blocks), post-install removed */
};
struct payload {
	char *image_sha256;         /* the ONE firmware file it belongs to */
	uint64_t image_size;
	struct lang *langs;
	size_t nlangs;
	struct buf order;           /* the release's file order (order_hints) */
};
int payload_parse(const struct buf *tar, struct payload *pl, char *err, size_t errlen);
struct lang *payload_lang(struct payload *pl, const char *code);
void payload_free(struct payload *pl);

/* ---- what the real apk + the image build would have written (fw_apkdb.c) ---- */
/* the packages into the tree; opens: the pages' language where the module's settings name none (its name and key), NULL: none */
int apply_langs(struct tree *t, struct lang **langs, size_t n, const struct lang *opens, char *err, size_t errlen);
#define DEFAULT_LANG_FILE "etc/uci-defaults/zz-luci-default-language"

#endif
