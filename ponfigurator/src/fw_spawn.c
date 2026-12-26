// SPDX-License-Identifier: GPL-2.0-only
/*
 * ponfigurator: run this same program as a child (its FW_CHILD modes, fw_erofs.c) and wait for it.
 * Linux and macOS: posix_spawn. Windows: CreateProcess (UTF-8 under the program's manifest) with each argument quoted by the
 * rules the C runtime parses back (backslashes before a quote doubled).
 * What the child says goes to WORKDIR/said, never to this program's own output; its last line is the reason when it failed.
 */
#include "fw.h"
#include "bar.h"
#include "priv.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
extern char **environ;
#endif

#define POLL_MS 100u

/* this program's own file, "" when the system does not say */
static void self_path(char *path, size_t cap)
{
	path[0] = 0;
#ifdef _WIN32
	DWORD k = GetModuleFileNameA(NULL, path, (DWORD)cap);
	if (!k || k >= cap)
		path[0] = 0;
#elif defined(__APPLE__)
	uint32_t n = (uint32_t)cap;
	if (_NSGetExecutablePath(path, &n))
		path[0] = 0;
#else
	ssize_t k = readlink("/proc/self/exe", path, cap - 1);
	path[k > 0 ? k : 0] = 0;
#endif
}

/* while it runs: a sign of life for the bar, and the user's stop */
static bool go_on(void)
{
	sleep_ms(POLL_MS);
	bar_bytes(BAR_NONE, 0);
	return !bar_stopping();
}

#ifdef _WIN32
static void quote(struct buf *b, const char *a)
{
	if (*a && !strpbrk(a, " \t\n\v\"")) {
		buf_adds(b, a);
		return;
	}
	buf_adds(b, "\"");
	for (const char *p = a;; p++) {
		size_t bs = 0;
		while (*p == '\\') {
			p++;
			bs++;
		}
		if (!*p || *p == '"')
			bs *= 2;
		while (bs--)
			buf_adds(b, "\\");
		if (!*p)
			break;
		if (*p == '"')
			buf_adds(b, "\\");
		buf_add(b, p, 1);
	}
	buf_adds(b, "\"");
}

static int run(const char *self, const char *const *args, char *err, size_t errlen)
{
	struct buf cl = { 0 };
	STARTUPINFOA si;
	PROCESS_INFORMATION pi;
	DWORD code = 1;
	quote(&cl, self);
	for (size_t i = 0; args[i]; i++) {
		buf_adds(&cl, " ");
		quote(&cl, args[i]);
	}
	memset(&si, 0, sizeof si);
	si.cb = sizeof si;
	BOOL ok = CreateProcessA(self, (char *)cl.p, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi);
	buf_free(&cl);
	if (!ok) {
		snprintf(err, errlen, "a helper process could not be started (Windows error %lu)", (unsigned long)GetLastError());
		return -1;
	}
	priv_child((long long)(intptr_t)pi.hProcess);
	while (WaitForSingleObject(pi.hProcess, 0) == WAIT_TIMEOUT)
		if (!go_on())
			TerminateProcess(pi.hProcess, 1);
	priv_child(0);
	GetExitCodeProcess(pi.hProcess, &code);
	CloseHandle(pi.hThread);
	CloseHandle(pi.hProcess);
	return code ? 1 : 0;
}
#else
static int run(const char *self, const char *const *args, char *err, size_t errlen)
{
	size_t n = 0;
	pid_t pid, r;
	int st = 0;
	while (args[n])
		n++;
	char **argv = xcalloc(n + 2, sizeof *argv);
	argv[0] = (char *)self;
	for (size_t i = 0; i < n; i++)
		argv[i + 1] = (char *)args[i];
	int k = posix_spawn(&pid, self, NULL, NULL, argv, environ);
	free(argv);
	if (k) {
		snprintf(err, errlen, "a helper process could not be started (%s)", strerror(k));
		return -1;
	}
	priv_child(pid);
	while (!(r = waitpid(pid, &st, WNOHANG)) || (r < 0 && errno == EINTR))
		if (!go_on())
			kill(pid, SIGKILL);
	priv_child(0);
	if (r == pid && WIFEXITED(st))
		return WEXITSTATUS(st) ? 1 : 0;
	snprintf(err, errlen, "a helper process was ended (signal %d)", r == pid && WIFSIGNALED(st) ? WTERMSIG(st) : 0);
	return -1;
}
#endif

int fw_child_run(const char *const *args, char *err, size_t errlen)
{
	char self[4096], said[1200];
	self_path(self, sizeof self);
	if (!self[0]) {
		snprintf(err, errlen, "this program's own file could not be found");
		return -1;
	}
	bar_command(0, 0);
	int rc = run(self, args, err, errlen);
	snprintf(said, sizeof said, "%s/said", args[1]);
	struct buf b = { 0 };
	if (rc > 0) {
		/* its last line */
		read_file(said, &b, (size_t)1 << 20);
		while (b.n && strchr("\r\n", b.p[b.n - 1]))
			b.p[--b.n] = 0;
		const char *nl = b.n ? strrchr(buf_str(&b), '\n') : NULL;
		snprintf(err, errlen, "%s", nl ? nl + 1 : b.n ? buf_str(&b) : N_("a helper process failed without a word"));
		buf_free(&b);
	}
	remove_path(said);
	return rc ? -1 : 0;
}
