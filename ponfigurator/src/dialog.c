// SPDX-License-Identifier: GPL-2.0-only
/*
 * ponfigurator: the system's file dialog (dialog.h).
 */
#ifdef _WIN32
#define COBJMACROS
#define INITGUID
#endif
#include "dialog.h"
#include "thr.h"
#include "omng_status.h"
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <shobjidl.h>
#else
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char **environ;
#endif

#define FOLDER_TITLE "Where to keep backups"
#define SAVE_TITLE "Save the firmware file as"

static mutex_t g_mu;
static struct {
	bool ready, open;
	int kind;
	char dir[1200], name[300];         /* where it begins: a folder that is there, and the file's name */
	char *path;                        /* chosen, NULL: cancelled */
	char err[300];
#ifndef _WIN32
	pid_t pid;                         /* the helper, 0 none */
#endif
} g;

/* the folder of a path (what is there of it), and the rest as the name of a file */
static void begin_at(const char *start)
{
	snprintf(g.dir, sizeof g.dir, "%s", start);
	g.name[0] = 0;
	bool last = g.kind == DIALOG_SAVE;
	while (g.dir[0] && (last || !path_is_dir(g.dir))) {
		char *a = strrchr(g.dir, '/'), *b = strrchr(g.dir, PATH_SEP), *c = a > b ? a : b;
		if (last)
			snprintf(g.name, sizeof g.name, "%s", c ? c + 1 : g.dir);
		last = false;
		if (!c || (c == g.dir && !c[1])) {
			g.dir[0] = 0;
			break;
		}
		c[c == g.dir ? 1 : 0] = 0;     /* ("/x" -> "/") */
	}
	if (!g.dir[0]) {
		const char *h = home_dir();
		snprintf(g.dir, sizeof g.dir, "%s", h ? h : ".");
	}
}

#ifdef _WIN32
static wchar_t *wide(const char *s)
{
	int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
	wchar_t *w = xcalloc((size_t)n + 1, sizeof *w);
	MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
	return w;
}

/* A window of this program's own, one pixel in the middle of the screen, always on top: the dialog it owns is above it, and so
 * above the browser, whether or not Windows lets this program take the keyboard. For the keyboard it asks as the thread that has
 * it now (AttachThreadInput): a program that runs behind another may not take it otherwise */
static HWND owner_make(void)
{
	HWND w = CreateWindowExA(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, "STATIC", PONF_NAME, WS_POPUP | WS_VISIBLE, GetSystemMetrics(SM_CXSCREEN) / 2,
				 GetSystemMetrics(SM_CYSCREEN) / 2, 1, 1, NULL, NULL, NULL, NULL);
	HWND front = GetForegroundWindow();
	DWORD me = GetCurrentThreadId(), other = front ? GetWindowThreadProcessId(front, NULL) : 0;
	bool tied = other && other != me && AttachThreadInput(me, other, TRUE);
	SetWindowPos(w, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
	BringWindowToTop(w);
	SetForegroundWindow(w);
	if (tied)
		AttachThreadInput(me, other, FALSE);
	return w;
}

static void ask(void)
{
	bool save = g.kind == DIALOG_SAVE;
	IFileDialog *d = NULL;
	IShellItem *it = NULL;
	wchar_t *dir = wide(g.dir), *name = wide(g.name), *title = wide(save ? SAVE_TITLE : FOLDER_TITLE), *got = NULL;
	DWORD o = 0;
	for (wchar_t *c = dir; *c; c++)
		if (*c == L'/')
			*c = L'\\';                /* (SHCreateItemFromParsingName takes the one form only) */
	HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
	bool com = SUCCEEDED(hr);
	HWND own = owner_make();
	hr = CoCreateInstance(save ? &CLSID_FileSaveDialog : &CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER,
			      save ? &IID_IFileSaveDialog : &IID_IFileOpenDialog, (void **)&d);
	if (SUCCEEDED(hr)) {
		IFileDialog_GetOptions(d, &o);
		/* (this program never writes over a file: it says so itself, so the dialog does not offer to) */
		o = save ? (o | FOS_FORCEFILESYSTEM) & ~(DWORD)FOS_OVERWRITEPROMPT : o | FOS_FORCEFILESYSTEM | FOS_PICKFOLDERS;
		IFileDialog_SetOptions(d, o);
		IFileDialog_SetTitle(d, title);
		if (save) {
			static const COMDLG_FILTERSPEC BIN = { L"Firmware file (*.bin)", L"*.bin" };
			IFileDialog_SetFileTypes(d, 1, &BIN);
			IFileDialog_SetDefaultExtension(d, L"bin");
			IFileDialog_SetFileName(d, name);
		}
		if (SUCCEEDED(SHCreateItemFromParsingName(dir, NULL, &IID_IShellItem, (void **)&it))) {
			IFileDialog_SetFolder(d, it);
			IShellItem_Release(it);
			it = NULL;
		}
		hr = IFileDialog_Show(d, own);
		if (SUCCEEDED(hr))
			hr = IFileDialog_GetResult(d, &it);
		if (SUCCEEDED(hr) && it)
			hr = IShellItem_GetDisplayName(it, SIGDN_FILESYSPATH, &got);
		if (it)
			IShellItem_Release(it);
		IFileDialog_Release(d);
	}
	if (SUCCEEDED(hr) && got) {
		int n = WideCharToMultiByte(CP_UTF8, 0, got, -1, NULL, 0, NULL, NULL);
		g.path = xcalloc((size_t)n + 1, 1);
		WideCharToMultiByte(CP_UTF8, 0, got, -1, g.path, n, NULL, NULL);
		CoTaskMemFree(got);
	} else if (hr != HRESULT_FROM_WIN32(ERROR_CANCELLED))
		snprintf(g.err, sizeof g.err, "The system's dialog did not open (Windows error 0x%08lx). Type the path instead.", (unsigned long)hr);
	DestroyWindow(own);
	if (com)
		CoUninitialize();
	free(dir);
	free(name);
	free(title);
}

bool dialog_there(void)
{
	return true;
}

void dialog_quit(void)
{
}
#else
/* the program `name` of PATH, NULL when it is not there */
static char *in_path(const char *name)
{
	const char *p = getenv("PATH");
	for (; p && *p; p += strcspn(p, ":"), p += *p == ':') {
		struct buf b = { 0 };
		buf_printf(&b, "%.*s/%s", (int)strcspn(p, ":"), p, name);
		if (!access(buf_str(&b), X_OK))
			return (char *)b.p;
		buf_free(&b);
	}
	return NULL;
}

/* the helper that shows the dialog: its path, NULL none. *zen: it is zenity */
static char *helper(bool *zen)
{
	*zen = false;
#ifdef __APPLE__
	return in_path("osascript");
#else
	const char *x = getenv("DISPLAY"), *w = getenv("WAYLAND_DISPLAY");
	if (!(x && *x) && !(w && *w))
		return NULL;
	char *p = in_path("zenity");
	*zen = p != NULL;
	return p ? p : in_path("kdialog");
#endif
}

bool dialog_there(void)
{
	bool zen;
	char *p = helper(&zen);
	free(p);
	return p != NULL;
}

/* run it: what it wrote (out, said), its exit code, -1 when it did not run to its end */
static int run(const char *prog, const char *const *args, struct buf *out, struct buf *said)
{
	int o[2], e[2], st = 0;
	posix_spawn_file_actions_t fa;
	pid_t pid = 0;
	if (pipe(o))
		return -1;
	if (pipe(e)) {
		close(o[0]);
		close(o[1]);
		return -1;
	}
	posix_spawn_file_actions_init(&fa);
	posix_spawn_file_actions_adddup2(&fa, o[1], 1);
	posix_spawn_file_actions_adddup2(&fa, e[1], 2);
	for (int i = 0; i < 2; i++) {
		posix_spawn_file_actions_addclose(&fa, o[i]);
		posix_spawn_file_actions_addclose(&fa, e[i]);
	}
	int k = posix_spawn(&pid, prog, &fa, NULL, (char *const *)args, environ);
	posix_spawn_file_actions_destroy(&fa);
	close(o[1]);
	close(e[1]);
	if (!k) {
		mutex_lock(&g_mu);
		g.pid = pid;
		mutex_unlock(&g_mu);
	}
	struct pollfd pf[2] = { { o[0], POLLIN, 0 }, { e[0], POLLIN, 0 } };
	struct buf *to[2] = { out, said };
	while (!k && (pf[0].fd >= 0 || pf[1].fd >= 0)) {
		if (poll(pf, 2, -1) < 0 && errno != EINTR)
			break;
		for (int i = 0; i < 2; i++)
			if (pf[i].fd >= 0 && pf[i].revents) {
				char b[1024];
				ssize_t n = read(pf[i].fd, b, sizeof b);
				if (n > 0 && to[i]->n < 65536)
					buf_add(to[i], b, (size_t)n);
				else if (n <= 0 && errno != EINTR)
					pf[i].fd = -1;
			}
	}
	close(o[0]);
	close(e[0]);
	if (k)
		return -1;
	while (waitpid(pid, &st, 0) < 0 && errno == EINTR)
		;
	mutex_lock(&g_mu);
	g.pid = 0;
	mutex_unlock(&g_mu);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static void ask(void)
{
	bool save = g.kind == DIALOG_SAVE, zen;
	char *prog = helper(&zen);
	const char *title = save ? SAVE_TITLE : FOLDER_TITLE;
	struct buf at = { 0 }, a1 = { 0 }, a2 = { 0 }, out = { 0 }, said = { 0 };
	const char *args[16];
	int n = 0;
	buf_printf(&at, "%s%s%s", g.dir, g.dir[strlen(g.dir) - 1] == '/' ? "" : "/", save ? g.name : "");
	args[n++] = prog;
#ifdef __APPLE__
	/* (the paths and the title are the script's arguments, never part of its text; activate: in front of the browser) */
	args[n++] = "-e";
	args[n++] = "on run argv";
	args[n++] = "-e";
	args[n++] = "tell current application to activate";
	args[n++] = "-e";
	args[n++] = save ? "POSIX path of (choose file name with prompt (item 1 of argv) default location (POSIX file (item 2 of argv)) "
			   "default name (item 3 of argv))"
			 : "POSIX path of (choose folder with prompt (item 1 of argv) default location (POSIX file (item 2 of argv)))";
	args[n++] = "-e";
	args[n++] = "end run";
	args[n++] = title;
	args[n++] = g.dir;
	args[n++] = g.name;
#else
	if (zen) {
		buf_printf(&a1, "--title=%s", title);
		buf_printf(&a2, "--filename=%s", buf_str(&at));
		args[n++] = "--file-selection";
		args[n++] = save ? "--save" : "--directory";
		args[n++] = buf_str(&a1);
		args[n++] = buf_str(&a2);
	} else {
		args[n++] = "--title";
		args[n++] = title;
		args[n++] = save ? "--getsavefilename" : "--getexistingdirectory";
		args[n++] = buf_str(&at);
	}
#endif
	args[n] = NULL;
	int rc = prog ? run(prog, args, &out, &said) : -1;
	while (out.n && out.p[out.n - 1] == '\n')
		out.p[--out.n] = 0;
	while (out.n > 1 && out.p[out.n - 1] == '/')       /* (macOS ends a folder's path with one) */
		out.p[--out.n] = 0;
	bool cancelled = rc == 1 && !out.n;
#ifdef __APPLE__
	cancelled = cancelled && strstr(buf_str(&said), "-128");       /* (its other failures end with 1, too) */
#endif
	if (rc == 0 && out.n)
		g.path = xstrdup(buf_str(&out));
	else if (!cancelled) {
		char why[200];
		first_line(buf_str(&said), why, sizeof why);
		snprintf(g.err, sizeof g.err, "The system's dialog did not open%s%.150s. Type the path instead.", why[0] ? ": " : "", why);
	}
	free(prog);
	buf_free(&at);
	buf_free(&a1);
	buf_free(&a2);
	buf_free(&out);
	buf_free(&said);
}

void dialog_quit(void)
{
	if (!g.ready)
		return;
	mutex_lock(&g_mu);
	if (g.pid)
		kill(g.pid, SIGTERM);
	mutex_unlock(&g_mu);
}
#endif

/* the file to write keeps its .bin: neither macOS's dialog nor Linux's puts one at the end of a name typed without it */
static void bin_name(void)
{
	size_t n = g.path ? strlen(g.path) : 0;
	if (!n || (n > 4 && g.path[n - 4] == '.' && (g.path[n - 3] | 32) == 'b' && (g.path[n - 2] | 32) == 'i' && (g.path[n - 1] | 32) == 'n'))
		return;
	char *p = xcalloc(n + 5, 1);
	snprintf(p, n + 5, "%s.bin", g.path);
	free(g.path);
	g.path = p;
}

static void thread(void *arg)
{
	(void)arg;
	ask();
	if (g.kind == DIALOG_SAVE)
		bin_name();
	mutex_lock(&g_mu);
	g.open = false;
	mutex_unlock(&g_mu);
}

/* (dialog_open and dialog_json are the server's thread's; the dialog's own writes path and err before it says that it is over) */
bool dialog_open(int kind, const char *start)
{
	if (!g.ready)
		mutex_init(&g_mu);
	g.ready = true;
	mutex_lock(&g_mu);
	bool ok = !g.open;
	g.open = true;
	mutex_unlock(&g_mu);
	if (!ok)
		return false;
	free(g.path);
	g.path = NULL;
	g.err[0] = 0;
	g.kind = kind;
	begin_at(start);
	if (!thread_start(thread, NULL)) {
		g.open = false;
		return false;
	}
	return true;
}

void dialog_json(struct buf *out)
{
	char t[8192];
	bool open = false;
	if (g.ready) {
		mutex_lock(&g_mu);
		open = g.open;
		mutex_unlock(&g_mu);
	}
	buf_printf(out, "{\"open\":%s", open ? "true" : "false");
	for (int i = 0; i < 2 && !open; i++) {
		const char *s = i ? (g.err[0] ? g.err : NULL) : g.path;
		strbuf sb;
		sb_init(&sb, t, sizeof t);
		if (s)
			omng_json_str(&sb, s);
		buf_adds(out, i ? ",\"error\":" : ",\"path\":");
		if (s && sb_ok(&sb))
			buf_add(out, t, sb.len);
		else
			buf_adds(out, "null");
	}
	buf_adds(out, "}\n");
}
