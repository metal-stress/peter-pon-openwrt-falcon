// SPDX-License-Identifier: GPL-2.0-only
/*
 * ponfigurator: its own temporary folders (priv.h).
 * The files of each folder are kept by their paths in fixed storage, so that a signal handler can remove them: it may call
 * unlink, rmdir and kill, and nothing that takes memory or a lock.
 */
#include "priv.h"
#include "thr.h"
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <dirent.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

#define PREFIX PONF_NAME "-"
#define DIRS 8
#define FILES 8

static struct dir {
	volatile sig_atomic_t used;
	char path[600];
	char file[FILES][800];              /* its files' paths, "" none */
#ifdef _WIN32
	HANDLE lock;
#else
	int lock;
#endif
} g[DIRS];
static mutex_t g_mu;
static volatile long long g_child;

static void rm(const char *p)
{
#ifdef _WIN32
	DeleteFileA(p);
#else
	unlink(p);
#endif
}

/* (async-signal-safe) */
static void clear(struct dir *d)
{
	char lock[620];
	size_t n = 0;
	for (int i = 0; i < FILES; i++)
		if (d->file[i][0])
			rm(d->file[i]);
#ifdef _WIN32
	CloseHandle(d->lock);
#endif
	while (d->path[n]) {
		lock[n] = d->path[n];
		n++;
	}
	memcpy(lock + n, "/lock", 6);
	rm(lock);
#ifdef _WIN32
	RemoveDirectoryA(d->path);
#else
	rmdir(d->path);
	close(d->lock);
#endif
	d->used = 0;
}

static void clear_all(void)
{
	for (int i = 0; i < DIRS; i++)
		if (g[i].used)
			clear(&g[i]);
}

#ifdef _WIN32
/* (runs in a thread of Windows' own; FALSE: the program then ends as it always does) */
static BOOL WINAPI on_console(DWORD what)
{
	(void)what;
	HANDLE c = (HANDLE)(intptr_t)g_child;
	if (c) {
		TerminateProcess(c, 1);
		WaitForSingleObject(c, 2000);       /* (its files are free once it has gone) */
	}
	clear_all();
	return FALSE;
}

void priv_signal(int sig)
{
	signal(sig, SIG_DFL);                       /* (the C runtime passes Ctrl-C on to on_console then) */
}
#else
static void on_end(int sig)
{
	if (g_child)
		kill((pid_t)g_child, SIGKILL);
	clear_all();
	signal(sig, SIG_DFL);
	raise(sig);
}

void priv_signal(int sig)
{
	signal(sig, on_end);
}
#endif

void priv_child(long long child)
{
	g_child = child;
}

static const char *root(void)
{
	const char *t = getenv("TMPDIR");
#ifdef _WIN32
	if (!t || !*t)
		t = getenv("TEMP");
#endif
	return t && *t ? t : "/tmp";
}

/* the lock of a folder: made and held (make), or taken when nobody holds it: true */
static bool lock_take(struct dir *d, bool make)
{
	char p[640];
	snprintf(p, sizeof p, "%s/lock", d->path);
#ifdef _WIN32
	d->lock = CreateFileA(p, GENERIC_READ | GENERIC_WRITE, 0, NULL, make ? CREATE_NEW : OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	return d->lock != INVALID_HANDLE_VALUE;
#else
	char q[660];
	snprintf(q, sizeof q, "%s.new", p);
	d->lock = open(make ? q : p, make ? O_RDWR | O_CREAT | O_EXCL | O_NOFOLLOW : O_RDWR | O_NOFOLLOW, 0600);
	if (d->lock < 0)
		return false;
	/* (locked before it has its name: another start never finds it free) */
	if (flock(d->lock, LOCK_EX | LOCK_NB) || (make && rename(q, p))) {
		close(d->lock);
		if (make)
			unlink(q);
		return false;
	}
	return true;
#endif
}

/* a folder an earlier run left: this user's alone, its lock free */
static void sweep_one(const char *path)
{
	static struct dir d;
	memset(&d, 0, sizeof d);
	if ((size_t)snprintf(d.path, sizeof d.path, "%s", path) >= sizeof d.path)
		return;
#ifdef _WIN32
	DWORD a = GetFileAttributesA(path);
	if (a == INVALID_FILE_ATTRIBUTES || !(a & FILE_ATTRIBUTE_DIRECTORY) || (a & FILE_ATTRIBUTE_REPARSE_POINT))
		return;
#else
	struct stat st;
	if (lstat(path, &st) || !S_ISDIR(st.st_mode) || st.st_uid != geteuid() || (st.st_mode & 077))
		return;
#endif
	if (!lock_take(&d, false))
		return;
	DIR *o = opendir(path);
	struct dirent *e;
	while (o && (e = readdir(o)))
		if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..") && strcmp(e->d_name, "lock")) {
			char f[900];
			snprintf(f, sizeof f, "%s/%s", path, e->d_name);
			rm(f);
		}
	if (o)
		closedir(o);
	clear(&d);
}

void priv_init(void)
{
	mutex_init(&g_mu);
	atexit(clear_all);
#ifdef _WIN32
	SetConsoleCtrlHandler(on_console, TRUE);
#else
	static const int SIG[] = { SIGINT, SIGTERM, SIGHUP };
	for (size_t i = 0; i < sizeof SIG / sizeof SIG[0]; i++)
		if (signal(SIG[i], SIG_IGN) != SIG_IGN)     /* (nohup's and a script's wish not to be ended is kept) */
			priv_signal(SIG[i]);
#endif
	DIR *o = opendir(root());
	struct dirent *e;
	while (o && (e = readdir(o))) {
		const char *x = e->d_name + strlen(PREFIX);
		if (strncmp(e->d_name, PREFIX, strlen(PREFIX)) || strlen(x) != 16 || strspn(x, "0123456789abcdef") != 16)
			continue;
		char p[900];
		snprintf(p, sizeof p, "%s/%s", root(), e->d_name);
		sweep_one(p);
	}
	if (o)
		closedir(o);
}

int priv_dir(char *out, size_t cap)
{
	int rc = -1;
	mutex_lock(&g_mu);
	struct dir *d = NULL;
	for (int i = 0; i < DIRS && !d; i++)
		if (!g[i].used)
			d = &g[i];
	for (int tries = 0; d && rc && tries < 8; tries++) {
		uint8_t rb[8];
		char hx[17];
		if (random_bytes(rb, sizeof rb))
			break;
		hex_of(rb, sizeof rb, hx);
		memset(d, 0, sizeof *d);
		if ((size_t)snprintf(d->path, sizeof d->path, "%s/" PREFIX "%s", root(), hx) >= sizeof d->path || strlen(d->path) >= cap)
			break;
		int k = new_dir(d->path);
		if (k > 0)
			continue;
		if (k < 0)
			break;
		if (!lock_take(d, true)) {
			remove_path(d->path);
			break;
		}
		snprintf(out, cap, "%s", d->path);
		d->used = 1;
		rc = 0;
	}
	mutex_unlock(&g_mu);
	return rc;
}

static struct dir *find(const char *dir)
{
	for (int i = 0; i < DIRS; i++)
		if (g[i].used && !strcmp(g[i].path, dir))
			return &g[i];
	return NULL;
}

void priv_file(const char *dir, const char *name)
{
	mutex_lock(&g_mu);
	struct dir *d = find(dir);
	for (int i = 0; d && i < FILES; i++)
		if (!d->file[i][0]) {
			char p[800];
			snprintf(p, sizeof p, "%s/%s", dir, name);
			memcpy(d->file[i] + 1, p + 1, sizeof p - 1);
			d->file[i][0] = p[0];       /* (last: a signal between sees none) */
			break;
		}
	mutex_unlock(&g_mu);
}

void priv_drop(const char *dir)
{
	mutex_lock(&g_mu);
	struct dir *d = find(dir);
	if (d)
		clear(d);
	mutex_unlock(&g_mu);
}
