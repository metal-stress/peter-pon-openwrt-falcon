# ponfigurator

ponfigurator puts Peter-Pon on a GPON SFP module and sets it up afterwards. It runs on your computer and talks to the module
over SSH. It reads the module, shows you what it found, makes a backup, and shows a plan of every write in order. Nothing
is written until you confirm that plan once.

## What it needs

- **The release** (`peter-pon-rNNN.7z`) as a file on your computer. The program itself comes in that archive's
  `ponfigurator/` folder: take it out, and give it the .7z as the file you received (a .zip or an unpacked release folder
  is read too). Windows 11 opens a .7z itself, Linux with 7-Zip, macOS with an app such as Keka or The Unarchiver. The
  program does not download anything, and it checks every file in the release against the release's checksums before use.
  It also says whose the release is: signed by the Peter-Pon project (r709 and later), or not signed (an older release, or a
  build of your own), which it installs just the same. A release that was changed after it was signed is asked about once
  before it is used (`--anyway` on the console).
- **The module reachable over SSH** from your computer, with its login and password (or a key file). For most modules
  that means the module in a host or adapter that gives it a network link, and your computer on the module's management
  address.
- **A module it handles:**
  - a Huawei MA5671A, or a module on the same board, running its vendor's firmware or a community build: Peter-Pon goes
    into the image that does not run;
  - a Nokia G-010S-A: converted to Peter-Pon by the release's own conversion script;
  - a Zyxel PMG3000-D20B: converted the same way. That script calls itself experimental, and the plan says so;
  - any module already running Peter-Pon: upgrade, the other image, both images, switching images, and set-up.

  Any other module is read and described, and nothing is written to it.

## Starting it

There is one program per system: `ponfigurator` (Linux), `ponfigurator.exe` (Windows), `ponfigurator-macos-arm64`
(Apple silicon) and `ponfigurator-macos-x86_64` (Intel Mac).

**The pages.** Double-click the program, or run `ponfigurator gui`. It serves its pages on this computer only
(127.0.0.1) and opens them in your browser. Closing the program from the pages ends it.

**The console.** Each verb does one thing:

| verb | example |
|---|---|
| `detect` reads the module and says what it is | `ponfigurator detect 192.168.1.10` |
| `backup` copies every flash partition into a new folder where you keep backups | `ponfigurator backup 192.168.1.10 ~/peter-pon-backups` |
| `install` shows the plan, then installs the release after one confirmation | `ponfigurator install 192.168.1.10 peter-pon-r999.7z --backup ~/peter-pon-backups` |
| `images` lists the firmware images: what each holds, which runs, which starts next | `ponfigurator images 192.168.1.10` |
| `start` makes the other image start next (Peter-Pon) | `ponfigurator start 192.168.1.10 image1` |
| `language` adds languages to the pages of a module that runs already (Peter-Pon) | `ponfigurator language 192.168.1.10 peter-pon-r999.7z pt,ru` |
| `firmware` builds languages into the firmware file; no module needed | `ponfigurator firmware peter-pon-r999.7z pt ru --out firmware-pt-ru.bin` |
| `setup` sets the address, the module password and the GPON identity (Peter-Pon) | `ponfigurator setup 192.168.1.10` |

`install` takes `--where other|inplace|both` and `--start new|keep` where the module has two images. It also takes
`--no-carry` (the new image starts with its own defaults), and `--dry-run` for the plan alone. On a module that runs
Peter-Pon r708 or newer, `--where other` writes the other image while the module works on. The settings go along, and the
module restarts once. The module's web pages keep the languages they have, or get the ones you name with
`--language CODE,CODE` (they open in the first; `none`: English): `install` builds them into the firmware before anything is
written. The password is asked for, or read from the environment variable `PONFIGURATOR_PASSWORD`. A key file can be named in `PONFIGURATOR_KEY_FILE`.
`ponfigurator --help` lists everything.

## What it never does

- **It writes no flash and no boot setting of its own.** Every write is made by the release's own scripts (the install,
  the upgrade, a board's conversion), by the Peter-Pon firmware's own functions (its image copy and its image switch), or
  by OpenWrt's own saving and restoring of settings. Each one is shown in the plan before you confirm it.
- **It stores nothing on your computer except the backups, where you say, and a firmware file you ask for.** The module's
  SSH host key is accepted for the session and is not saved, and neither is your password. Your browser remembers where you
  keep backups.
- **It downloads nothing** and contacts nothing but the module you name.

## The languages of the module's web pages

The firmware's pages are in English. A release carries seven more languages, and the program builds the ones you choose into
the firmware file, as if the firmware had been made with them: the pages have them from the first start, a reset to defaults
keeps them, and they take no room from the module's settings. The pages open in the language you choose for that; the others
are on *System > System > Language and Style*.

- **While installing:** choose them on the *Install* page, or with `--language pt,ru` (`none,pt`: the pages open in English).
  An upgrade takes the languages the module has along by itself. The plan names the file that was built, its languages and its
  checksum, and every language the module has now and will not have afterwards.
  The project's signature does not cover a file built on your computer: the module calls it "not signed", and installs it.
- **Only the file, without a module:** *Only add a language to the firmware file* on the first page, or
  `ponfigurator firmware`. Write the file from
  *System > Backup / Flash Firmware* on the module's pages.

It takes about a quarter of a minute. Before it adds anything, the program rebuilds the release's own firmware and compares it
with the release byte for byte; afterwards it reads the new file back. If either check fails, it makes no file and says so.
There is not room for all seven at once. Languages that do not fit are refused before anything is written, with how much too
large the firmware would be.

## The program's own language

Its pages are in English, Arabic, Italian, Malay, Portuguese, Russian, Turkish and Simplified Chinese. They follow your browser's
language; the list at the foot of the page changes it, and your browser remembers the choice. The console is in English. What a
release's installer says of a refusal or a stop can stay English too, marked as the installer's own message.

To correct a translation, change `i18n/CODE.po`. For a language that is not there yet, fill in `i18n/ponfigurator.pot` (every
text, where it is shown, notes), add the language to `tools/i18n.py` and `src/lang.c`, and run
`make translation CODE=xx FILE=xx.po`: it names every text whose values do not fit.

## Backups

Before a firmware is replaced, the program makes a backup of the module and verifies each file against a checksum computed on
the module. `ponfigurator backup` copies every flash partition the same way. You name the place where you keep backups, once
for every module: any folder, `peter-pon-backups` in your home folder unless you choose another. The program makes a folder of
its own there for each backup, such as `MA5671A-2F41/2026-12-24_1305`: the module's model with the last four characters of its GPON
serial number, then the date and the time. It never writes over an older backup. On a module older than Peter-Pon r708, settings
carried from one image to the other are saved in the same folder.

A backup is the only other copy of the module's laser calibration and identity: its GPON serial number,
password and MAC address. **Keep it, keep a second copy, and do not share it.** Without the calibration the module's
laser does not work, and no other module's calibration can replace it.

## While it works

A bar shows how far the backup or the installation is: the step, how much of it is done, and the time so far. It moves only
by what is really done. A step that cannot be measured, such as the module writing its flash or restarting, shows a moving
stripe and the time it has taken. When the module has been silent for 15 seconds, the program says so and goes on counting. A
copy in which nothing has moved for a minute is given up, and the program says why.

Under the bar one line says what is happening to the module: only reading, or writing to its flash. **While it writes, do not
restart or unplug the module, however long a step takes.**

While it only reads you can stop it: *Stop* beside the bar, or Ctrl-C on the console. What it had sent into the module's memory
is removed, and a backup it had begun is not complete.

## If the connection drops during a run

An upgrade over the running version ends the connection by itself when the module takes over. That is expected: the program
waits for the restart and checks which release runs then.

Once confirmed, the installation runs on the module itself. A dropped connection does not stop it, and the program
writes nothing more to recover. It reports the last step the module reported and the way back named in the plan, and
offers to check the module again. Do not power off the module meanwhile. An install can be started again on a module
that stopped half-way: the plan it shows then is what remains to be done. If the module does not come back, the way back
in the plan and the backup are what you need.

## Unsigned programs

The programs are not signed with a paid certificate, so both Windows and macOS warn before the first start:

- **Windows** shows "Windows protected your PC" (SmartScreen). Choose *More info*, then *Run anyway*.
- **macOS** says the program cannot be opened because Apple cannot check it. Open *System Settings → Privacy & Security*
  and choose *Open Anyway*, or right-click the program and choose *Open*. If you downloaded it, you may first need to make
  it runnable: `chmod +x ponfigurator-macos-arm64`.
- **Linux**: `chmod +x ponfigurator` after downloading.

The warnings mean the program is unknown to the system. They say nothing either way about what it does. The complete
source is the project's public repository, https://github.com/metal-stress/peter-pon-openwrt-falcon, at the tag of the
release the program came with (`ponfigurator/`, and `tree/package/gpon/omci-utils-ng/src` for the module identification
core); the archives it is built from are listed in `SOURCES.txt`.

## How it was tested, and what is not tested yet

Every function was tested against **simulated modules**: programs that stand in for a module's shell, flash, boot settings,
restarts and firmware functions, for each board and image layout it handles. These tests check that what is written
matches the plan, that nothing is written before the confirmation, that a refusal or a failed step stops the run and says
what state the module is in, and that a dropped connection is reported correctly.

<!-- tested: generated from src/tested.h by tools/tested_gen.py; edit that file, not this section -->

What this program has been run on so far. It supports every board and computer below; where it has not
been run on the real thing, it says so where it matters.

| board | run on |
|---|---|
| Huawei MA5671A | a real module: upgrade in place, the other image, both images, the image switch, set-up, and a cross-flash from the vendor's firmware line |
| Nokia G-010S-A | an installation on a real module, by a user, in ten minutes |
| Zyxel PMG3000-D20B | not yet |

| program for | run on |
|---|---|
| Linux (x86-64) | a PC |
| Windows (x86-64) | Windows 11 in a virtual machine: detect and an installation on a real module |
| macOS (x86-64) | not yet |
| macOS (Apple silicon) | not yet |

<!-- /tested -->
