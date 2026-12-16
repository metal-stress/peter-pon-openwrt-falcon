/* SPDX-License-Identifier: GPL-2.0-only */
/* io_read_full and io_read_file: a read error after the first bytes is -errno, not a short count that looks like EOF
 * (ucf_load would parse the first part of /etc/config/<pkg> as the whole file). The second read() of the test file fails
 * with EIO (-Wl,--wrap=read). lib/io is MIPS only: built static for MIPS and run under qemu. make test-io-read-full */
#include "io/io.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

ssize_t __real_read(int fd, void *buf, size_t n);
ssize_t __wrap_read(int fd, void *buf, size_t n);
static int g_fail_fd = -1, g_calls;

/* the first read of g_fail_fd returns at most 4 bytes, the second fails with EIO */
ssize_t __wrap_read(int fd, void *buf, size_t n)
{
	if (fd != g_fail_fd) return __real_read(fd, buf, n);
	if (++g_calls == 1) return __real_read(fd, buf, n < 4 ? n : 4);
	errno = EIO;
	return -1;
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
	char path[] = "/tmp/io_read_full_test.XXXXXX";
	int w = mkstemp(path);
	if (w < 0 || write(w, "config gpon 'onu'\n", 18) != 18) return 2;
	close(w);

	char buf[64];
	int fd = open(path, O_RDONLY);
	g_fail_fd = fd, g_calls = 0;
	long n = io_read_full(fd, buf, sizeof buf);
	close(fd);
	check("io_read_full: an error after 4 bytes is -EIO", n == -EIO);

	/* io_read_file opens its own descriptor: the lowest free number, the one just closed */
	g_calls = 0;
	n = io_read_file(path, buf, sizeof buf);
	check("io_read_file: the same error, not a cut file", n == -EIO);

	/* no error: the whole file, as before */
	g_fail_fd = -1;
	fd = open(path, O_RDONLY);
	n = io_read_full(fd, buf, sizeof buf);
	close(fd);
	check("io_read_full: a whole file", n == 18);

	unlink(path);
	if (fails) {
		printf("io_read_full: %d failed\n", fails);
		return 1;
	}
	printf("io_read_full: all passed\n");
	return 0;
}
