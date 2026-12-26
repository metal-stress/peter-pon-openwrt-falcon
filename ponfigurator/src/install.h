/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * ponfigurator: the install step — a release onto a module, by the module-side script that owns that path, driven ONLY by the
 * script's machine records (--machine: facts, plan, step, refused, end; each script's header is the contract).
 *
 * THE FOUR SITUATIONS (the probe decides which; the script decides everything else):
 *   upgrade     Peter-Pon runs: `install.sh IMAGE` (the in-place upgrade, settings kept). A backup is offered, not required.
 *   free_slot   the MA5671A's board family on another firmware: `install.sh IMAGE --free-slot`. A backup is REQUIRED first (the
 *               folder is the only copy of the unit's calibration and identity): made when --backup PLACE is given, else
 *               refused.
 *   g010sa      a Nokia G-010S-A on Nokia's layout: `g010sa.sh convert IMAGE`. Its backup IS the helper's protocol (the script's
 *               read + verify-backup), which is also the proof convert asks for; not needed when the script's facts say the
 *               backup is complete (facts.backup.complete: every copy verified in this start, or the conversion's record).
 *   pmg3000     a Zyxel PMG3000-D20B on T&W's layout: `pmg3000.sh convert IMAGE`, the same way; the script calls itself
 *               experimental (facts.experimental) and the plan shown says so in its words (facts.experimental_text).
 * THE STEPS: the release opened and proven; the probe; the backup (above); the script and the image sent to the module's /tmp
 * (each proven by the module's md5sum); the script's dry run with --machine — its plan is what the user confirms (refused:
 * its reason and its one command, exit 2); after ONE confirmation the same command without --dry-run, its step records the
 * progress; plan.restart says who restarts the module — "script" (the script or the program it hands over to), "user" (this
 * program then runs plan.restart_command, the command the script's lines name) or "none" — and after a restart the module is
 * waited for at plan.address (bounded), probed again, and the closing says what runs now, the script's way back and the next
 * step (set-up). A connection lost before the end record: the last step seen, the plan's undo, how to look; exit 1; nothing is
 * ever written again by this program to recover. THE HAND-OVER is no such loss: in the last step of an upgrade in place
 * (sysupgrade) and of the Zyxel's conversion (the part that runs from memory) the module ends every session itself, and whether
 * the script's last records still arrive is chance. From that step on the program waits for the restart either way, and what the
 * module runs then says how it went.
 * WHAT IS READ: the records only (the scripts' human lines are for a person at the module). A script whose records lack a
 * field this program reads is older than PONF_FIRST_RELEASE, and refused as too old, naming it.
 * THE REVISIONS: on Peter-Pon (facts.ours), the plan document carries the revision running (facts.release) and the one offered
 * (the release's label) and says whether the offered one is the same, older or newer; the script decides what to do with it.
 * THE CHOICES (seq.c; what the detect document's install_choices offers on this module, nothing else): WHERE — on another
 * firmware the other image (install.sh's free-slot install) or both (that, then the firmware's own copy of the new image, with its
 * settings, into the first one); on Peter-Pon with two slots this image in place (the upgrade), the other image or both (the
 * upgrade, then the firmware's copy); THEN START FROM — the image just written (the script's own commit) or keep starting the image
 * that ran (the firmware's slot switch after the write). One slot, a conversion: the script's only way. The plan states every write
 * up front, one line each, in the order the run makes them, each naming what that image holds then (seq.c THE WRITES); ONE
 * confirmation covers all of it; a later step that cannot start ends the run there, saying what is installed and what is not. Every write is the script's or the firmware's own function: the program writes no
 * flash and no boot setting itself.
 * THE OTHER IMAGE OF A PETER-PON MODULE: with r708 or newer the running firmware writes it (install.sh --free-slot, its progress
 * records) with this image's settings while the module works on, and the restart takes the settings of that moment along;
 * --no-carry and --start keep are the script's --no-settings and --no-start, so nothing is left to do after it. When the module
 * or the release is older (in the sources: OLDER THAN R708), this program carries the settings: OpenWrt's settings archive taken
 * into the backup folder before, restored after the new image's first start, then a restart that applies them.
 * THE PAGES' LANGUAGES (langfw.h): those chosen, or those the module's pages have now and the one its settings name, are built
 * into the firmware before anything is sent to the module; the file built is the firmware of this installation, for every script
 * and check, and the plan begins with it and its checksum. The plan names each language the module has and the new firmware will
 * not. A module whose settings go along and name another language than the one chosen for its pages gets that setting once the new
 * firmware runs (lang.h lang_use); its failure is said and never makes the installation a failed one.
 * THE SWITCH alone (start): on Peter-Pon with two slots, the firmware's slot switch (luci.gpon slot_switch), its plan from the
 * firmware's own slot state (luci.gpon slot), one confirmation.
 * RESUMING: nothing is kept between runs; started again on a module half-way, the probe and the script's own dry run say where
 * it stands, and the plan shown is what remains.
 */
#ifndef PONF_INSTALL_H
#define PONF_INSTALL_H

#include "engine.h"
#include "release.h"
#include "lang.h"
#include "langfw.h"
#include "tr.h"

#define INSTALL_WAIT_S 600u         /* the wait for the module after a restart */

struct install_opts {
	const char *release;
	const char *backup;         /* the place where backups are kept (engine.h), or NULL */
	bool dry_run;
	const char *where;          /* other | inplace | both, NULL: the first this module allows */
	const char *start;          /* new | keep, NULL: new */
	bool no_carry;              /* the other image of a Peter-Pon module: do not carry this image's settings */
	const char *lang;           /* the languages (lang.h: a list, the first the pages' or none), NULL: the module's setting stays */
	const char *langs;          /* lang NULL: the languages the firmware gets besides that one, NULL: those the module has */
	const char *switch_to;      /* the switch alone (start ADDRESS IMAGE): the image to start; release unused */
};

struct inst {
	struct transport t;
	bool open;
	char address[300], login[64];
	char *password;
	struct release rel;
	bool rel_open;
	struct buf probe;           /* the probe's document */
	char situation[16], script[32], command[600], image_remote[300];
	char running[16], revision[32], board[16];
	struct buf backup;          /* the backup's document, when one was made */
	struct buf facts, plan, refused, end, steps, text;
	char boot_id[40];           /* the start the module runs in, as its kernel names it (inst_boot_id; "" it does not say) */
	char last_step[96];
	char restart_by[8];         /* plan.restart: script | user | none */
	char restart_cmd[200];      /* plan.restart_command, when restart_by is user */
	bool experimental, backup_required;
	char experimental_text[1200];
	char untested[600];         /* the board has not been run on as a real unit (tested.h): the plan's notice, "" when it has */
	const char *untested_link;  /* the address that notice ends with */
	char running_rev[32];       /* facts.release when Peter-Pon runs (facts.ours), else "" */
	char offered_is[8];         /* the release offered against running_rev: same | older | newer ("" when not comparable) */
	/* the choices (seq.c) */
	char where[8], start[8];    /* "" when this module offers no choice */
	bool carry, switch_only;                    /* carry: OLDER THAN R708, by this program */
	bool own_write;                             /* the running firmware writes the other image itself (r708 or newer) */
	bool keeps;                                 /* ... with this image's settings */
	bool stays;                                 /* ... and the image that runs still starts: no restart */
	char run_slot[16], other_slot[16];          /* image0 / image1 ("" unknown) */
	char run_holds[96], other_holds[96];        /* what each holds, in words */
	bool place;                                 /* a place for backups was given */
	char folder[1100];                          /* this run's own folder in it, once made (the settings archive goes there too) */
	char archive[1200];                         /* the settings archive's file, "" none */
	struct buf members;                         /* its member names, one per line */
	struct buf switch_slot;                     /* the switch alone: the firmware's slot state (luci.gpon slot) */
	/* what the plan IS, settled from the script's dry run (seq_resolve) */
	bool copy;                                  /* the script's copy (plan.mode "copy": the release that runs, into the other
						     * image, by the firmware's own copy WITH the settings; no restart, the image that
						     * starts unchanged): no carry of this program's own */
	char next_slot[16];                         /* the image that starts next once every step ran ("" not stated) */
	char switch_to[16];                         /* the firmware's image switch after the script, to make --start true ("" none) */
	char back_switch[16];                       /* the way back is the switch again, to this image ("" not that) */
	char back_none[16];                         /* no way back is needed: this image (the one that runs) still starts next
						     * once every step ran — the copy kept, or the switch back after --start keep */
	struct langfw fw;                           /* the firmware with languages built in; its name "": the release's own file */
	char lang_use[12];                          /* the language the settings are set to at the end (lang.h), "" nothing to do */
	bool lang_refused;                          /* the languages are what was refused: the console says how to name others */
	bool lang_later;                            /* the new firmware does not start in this run: that is the user's to do */
	/* the languages the module has (lang.h: lists) and the new firmware will not: not chosen, not in the release, and in the
	 * release as packages only (one without language data) */
	char lang_left[LANGS_LEN], lang_none[LANGS_LEN], lang_lost[LANGS_LEN];
	bool other_fw;                              /* the module runs another firmware than Peter-Pon (the vendor's, a build of it) */
};

/* seq.c — the choices and the steps after the script (install.c calls them) */
int seq_choose(struct inst *in, const struct install_opts *o, char *err, size_t errlen);
void seq_plan_json(const struct inst *in, struct buf *doc);
void seq_plan_text(const struct inst *in, struct buf *t);
/* after the script's dry run: what the plan IS (in->copy), the image that starts next, the switch that makes --start true */
void seq_resolve(struct inst *in);
/* the languages' part: before the script, the firmware built with them (probed: the module was read, so its own are known; those
 * chosen need no module, and are built before the connection); then, from the plan, in->lang_use and what is not taken along */
int seq_language_build(struct inst *in, const struct install_opts *o, bool probed, const struct progress *p, char *err, size_t errlen);
void seq_language(struct inst *in, const struct install_opts *o);
/* the boot setting the program's own image switch writes (committed_image: now -> to, at plan step *step): false when none */
bool seq_switch_setting(const struct inst *in, char *now, char *to, unsigned *step);
int seq_settings_save(struct inst *in, const struct progress *p, char *err, size_t errlen);
/* the steps after the script into the run's bar, and each of them as it runs */
void seq_bar(const struct inst *in);
int seq_after(struct inst *in, const char *addr, const struct progress *p, struct buf *later, struct buf *after, char *err,
	      size_t errlen);
int seq_switch_plan(struct inst *in, const char *image, const struct progress *p, struct buf *doc, char *err, size_t errlen);
int seq_switch_run(struct inst *in, const struct progress *p, struct buf *doc, char *err, size_t errlen);
/* install.c — the open connection's module names the start it runs in: into in->boot_id (every new connection of a run) */
void inst_boot_id(struct inst *in);
/* install.c — wait for the module at addr after a restart (bounded): 0 and its probe document in after (empty_pw: it answered
 * only to root with no password), -1 it did not answer, -2 it still answers and has not restarted. A module that still shows
 * in->boot_id has not restarted yet: it is asked again; one that does not name its start is taken as it answers. usual_s: how long it usually takes, 0 not known */
int inst_wait(struct inst *in, const char *addr, unsigned usual_s, const struct progress *p, struct buf *after, bool *empty_pw);
/* install.c — the run's bar begins (bar.h): its steps are the confirmed plan's, the restart and the steps after the script */
void install_bar(const struct inst *in);
/* install.c — the plan is not going to be run: the firmware image sent for it leaves the module's memory */
void inst_unsend(struct inst *in);
/* install.c — "image1" -> "image 1" ("Image 1" at a sentence's start); any other name as it is */
void img_words(const char *slot, bool capital, char *out, size_t cap);

/* everything up to the confirmation: RC_OK (in->plan holds the plan to confirm; with dry_run that is the end), RC_REFUSED
 * (err: the reason; nothing was written), RC_FAIL. doc = the plan's document */
int install_plan(struct inst *in, const char *address, const char *login, const char *password, const struct install_opts *o,
		 const struct progress *p, struct buf *doc, char *err, size_t errlen);
/* after the confirmation: the run, the wait, the probe, the closing. RC_OK / RC_REFUSED / RC_FAIL (err: the state) */
int install_run(struct inst *in, const struct progress *p, struct buf *doc, char *err, size_t errlen);
void install_free(struct inst *in);
/* backup with a release at hand: on a board whose PC helper exists, on its own layout, the helper's protocol with the release's
 * (proven) script; else the plain backup */
int engine_backup_release(const char *address, const char *login, const char *password, const char *folder,
			  const char *release, const struct progress *p, struct buf *result, char *err, size_t errlen);

#endif
