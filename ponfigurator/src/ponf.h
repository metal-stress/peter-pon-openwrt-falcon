/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * ponfigurator — the PC tool for a FALC ON GPON module: it connects over SSH, identifies the module (board, flash, firmware,
 * slots) and, in later steps, backs it up, cross-flashes it to Peter-Pon through the firmware's own installer scripts and sets it
 * up. Shared declarations.
 *
 * THE RULES IT IS BUILT UNDER: the flashing logic has ONE home — the module-side scripts (install.sh, g010sa.sh, pmg3000.sh); this
 * program connects, identifies, sends, runs them and shows their plan and result, and never writes flash or a boot setting by a
 * decision of its own. One program, two faces (a console verb, or pages on 127.0.0.1); both call the same engine. Identity
 * values (serial, PLOAM password, LOID, MAC) never leave the engine: the documents say present / absent. (One piece does: the last
 * four characters of the serial are in the name of a backup's folder, so that a person finds a module's backups again.)
 */
#ifndef PONF_H
#define PONF_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>

#define PONF_NAME    "ponfigurator"
#define PONF_VERSION "0.1"
#define PONF_SCHEMA  "ponfigurator/1"
/* the oldest release whose module-side scripts print every machine record this program reads (their header tables): an older
 * one is refused as too old, naming this */
#define PONF_FIRST_RELEASE "r705"

/* exit codes: the module-side scripts' own convention */
enum {
	RC_OK = 0,        /* done */
	RC_FAIL = 1,      /* failed: the message says the state the module is in */
	RC_REFUSED = 2,   /* refused: nothing was written */
	RC_USAGE = 3,     /* bad arguments */
};

/* ---- buffers and messages (util.c) ---- */
struct buf {
	uint8_t *p;       /* always NUL-terminated past n when non-NULL (text readers rely on it; binary data may hold NULs) */
	size_t n, cap;
};
void buf_add(struct buf *b, const void *p, size_t n);
void buf_adds(struct buf *b, const char *s);
__attribute__((format(printf, 2, 3))) void buf_printf(struct buf *b, const char *fmt, ...);
void buf_reset(struct buf *b);
void buf_free(struct buf *b);
/* overwrite the bytes, then free: a buffer that held a password or an identity value */
void buf_wipe(struct buf *b);
const char *buf_str(const struct buf *b);          /* "" for an empty buffer */
void *xmalloc(size_t n);
void *xcalloc(size_t a, size_t b);
void *xrealloc(void *p, size_t n);
char *xstrdup(const char *s);
/* a text the pages show in the reader's language, where tools/i18n.py cannot see that by itself (its header says what it sees); the
 * console says it as it is, in English */
#define N_(s) s
/* the same place's text when only the console says it */
#define C_(s) s
/* one more sentence after what a message says already */
void say_more(char *msg, size_t cap, const char *sentence);
#define NOTHING_WRITTEN N_("Nothing was written")
char *xstrndup(const char *s, size_t n);
__attribute__((noreturn, format(printf, 2, 3))) void die(int rc, const char *fmt, ...);
__attribute__((format(printf, 1, 2))) void say(const char *fmt, ...);   /* a line on stderr, prefixed "ponfigurator: " */

/* ---- files ---- */
/* a whole file into out (at most max bytes): 0, -1 it does not exist, -2 unreadable or larger than max */
int read_file(const char *path, struct buf *out, size_t max);
/* write a whole file (created, or truncated): 0 or -1 */
int write_file(const char *path, const void *p, size_t n);
bool path_is_dir(const char *path);
/* a directory with nothing in it (or none at all): true */
bool dir_empty(const char *path);
#ifdef _WIN32
#define PATH_SEP '\\'
#else
#define PATH_SEP '/'
#endif
int new_dir(const char *path);                    /* a directory this call made (0700): 0; 1 something is there already; -1 */
int make_dirs(const char *path);                  /* it and what is missing above it: 0 (made, or it was there) or -1 */
/* remove a file or an empty directory: 0 or -1 */
int remove_path(const char *path);
/* the user's home folder (HOME; on Windows USERPROFILE too), NULL when none is set */
const char *home_dir(void);

/* ---- hashes, randomness, time ---- */
void md5_hex(const void *p, size_t n, char out[33]);
void sha256_raw(const void *p, size_t n, uint8_t out[32]);
void hex_of(const uint8_t *p, size_t n, char *out);          /* 2n lower-case digits + NUL */
void base64_of(const uint8_t *p, size_t n, char *out, size_t cap);   /* unpadded, as OpenSSH prints a key's SHA256: */
int random_bytes(void *p, size_t n);                           /* 0, or -1 when the system gives none */
uint64_t now_ms(void);                                         /* monotonic */
void sleep_ms(unsigned ms);

/* ---- text ---- */
/* the shell's single-quoted form of s ('it'\''s'): every byte kept, nothing expanded */
char *sh_quote(const char *s);
/* the value of KEY in a release file's KEY=VALUE / KEY="VALUE" / KEY='VALUE' lines (quotes removed) into out; false when absent */
bool kv_get(const char *text, const char *key, char *out, size_t cap);
/* the first line of s (up to '\n', '\r' dropped) into out */
void first_line(const char *s, char *out, size_t cap);

/* ---- the console ---- */
/* the password: the environment variable PONF_PASSWORD_ENV when set, else asked on the terminal without echo. NULL when none
 * could be read (no terminal and no variable) */
#define PONF_PASSWORD_ENV "PONFIGURATOR_PASSWORD"
char *ask_password(const char *prompt);
/* one line from the terminal (noecho: without echo); NULL when there is no terminal */
char *ask_line(const char *prompt, bool noecho);
/* open url in the system's browser (best effort: false when no opener ran) */
bool open_browser(const char *url);

/* ---- sockets (net.c): one portable layer for the SSH connection and the page server ---- */
#ifdef _WIN32
typedef uintptr_t sock_t;
#define SOCK_BAD ((sock_t)~(uintptr_t)0)
#else
typedef int sock_t;
#define SOCK_BAD (-1)
#endif
int net_init(void);
/* a TCP connection to host:port within timeout_ms: the socket, or SOCK_BAD with the reason in err */
sock_t net_connect(const char *host, const char *port, unsigned timeout_ms, char *err, size_t errlen);
/* a listening socket on 127.0.0.1 (port 0 = a free one); *port = the port it took */
sock_t net_listen_local(unsigned short *port, char *err, size_t errlen);
sock_t net_accept(sock_t s);
int net_set_nonblock(sock_t s, bool on);
/* wait until s is readable (want_read) or writable within timeout_ms: 1 ready, 0 timeout, -1 error */
int net_wait(sock_t s, bool want_read, bool want_write, unsigned timeout_ms);
/* wait until one of n sockets is readable: its place in the list, or -1 */
int net_wait_any(const sock_t *s, int n);
long net_send(sock_t s, const void *p, size_t n);
long net_recv(sock_t s, void *p, size_t n);
void net_close(sock_t s);

#endif
