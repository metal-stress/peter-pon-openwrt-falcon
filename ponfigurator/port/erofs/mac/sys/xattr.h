/* SPDX-License-Identifier: GPL-2.0-only */
/* the toolchain's macOS headers have no sys/xattr.h: the calls of libSystem erofs-utils' lib/xattr.c names, as Apple declares them.
 * The program never comes to them (its files' attributes are a tar stream's, and mkfs runs with -x-1). */
#ifndef PONF_EROFS_MAC_XATTR_H
#define PONF_EROFS_MAC_XATTR_H
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>
#define XATTR_NOFOLLOW 0x0001
ssize_t getxattr(const char *path, const char *name, void *value, size_t size, uint32_t position, int options);
ssize_t listxattr(const char *path, char *names, size_t size, int options);
int setxattr(const char *path, const char *name, const void *value, size_t size, uint32_t position, int options);
#endif
