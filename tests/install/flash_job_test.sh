#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# install.sh's free-slot write job: an image whose file name holds shell syntax (a quote, a backtick, $(...)) is written
# under that exact name, and nothing in the name runs. The test takes the job's lines from install/install.sh as they stand
# (from `cat > "$DOFLASH"` to the line that starts it), runs them in the foreground with a stand-in for mtd that records
# its arguments, and checks what mtd was given, the log, the marker and the lock. Run from anywhere:
# sh tests/install/flash_job_test.sh
set -u
here=$(cd "$(dirname "$0")" && pwd)
script=${INSTALL_SH:-"$here/../../install/install.sh"}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
fails=0
fail() { echo "FAIL $*"; fails=$((fails + 1)); }

# the stand-in for mtd: one line per call, its arguments separated by '|'; it says what it did on stdout (the job's log)
cat > "$work/mtd" <<'EOF'
#!/bin/sh
{ printf '%s' "$1"; shift; for a in "$@"; do printf '|%s' "$a"; done; echo; } >> "${0%/*}/calls"
echo "mtd did its part"
EOF
chmod +x "$work/mtd"

# the job's lines, started in the foreground (the trailing & dropped)
sed -n '/^[[:space:]]*cat > "\$DOFLASH"/,/^[[:space:]]*sh "\$DOFLASH"/p' "$script" | sed '$s/[[:space:]]*&[[:space:]]*$//' > "$work/job"
[ -s "$work/job" ] || { echo "FAIL the write job was not found in $script"; exit 1; }
# the range must end at the line that starts the job: else sed ran to the end of install.sh and the rest would be sourced
tail -n 1 "$work/job" | grep -q '^[[:space:]]*sh "\$DOFLASH"' || { echo "FAIL the end of the write job was not found in $script"; exit 1; }

run_job() {
	rm -f "$work/calls" "$work/mark" "$work/log"
	mkdir -p "$work/lock"
	( MTD="$work/mtd"; IMAGE=$1; FREE_NAME=image1; MLOG="$work/log"; MARK="$work/mark"; LOCK="$work/lock"
	  DOFLASH="$work/doflash.sh"; cd "$work" && . "$work/job" )
}

# what every run leaves: both mtd lines in the log, the lock released
check_end() {
	[ "$(grep -c 'mtd did its part' "$work/log" 2>/dev/null)" = 2 ] || fail "$1: log '$(cat "$work/log" 2>/dev/null)'"
	[ ! -d "$work/lock" ] || fail "$1: the lock is still held"
}

# an ordinary name
run_job "/tmp/fw-sysupgrade.bin"
[ "$(sed -n 2p "$work/calls" 2>/dev/null)" = "-n|write|/tmp/fw-sysupgrade.bin|image1" ] || fail "plain name: mtd got '$(sed -n 2p "$work/calls" 2>/dev/null)'"
[ "$(cat "$work/mark" 2>/dev/null)" = "ERASE_RC=0 WRITE_RC=0" ] || fail "plain name: marker '$(cat "$work/mark" 2>/dev/null)'"
check_end "plain name"

# names with shell syntax in them: each reaches mtd unchanged, and nothing in them runs
for name in '/tmp/fw"1-sysupgrade.bin' '/tmp/a`touch canary1`-sysupgrade.bin' '/tmp/a$(touch canary2)-sysupgrade.bin'; do
	run_job "$name"
	[ "$(sed -n 1p "$work/calls" 2>/dev/null)" = "erase|image1" ] || fail "$name: erase got '$(sed -n 1p "$work/calls" 2>/dev/null)'"
	[ "$(sed -n 2p "$work/calls" 2>/dev/null)" = "-n|write|$name|image1" ] || fail "$name: write got '$(sed -n 2p "$work/calls" 2>/dev/null)'"
	[ "$(cat "$work/mark" 2>/dev/null)" = "ERASE_RC=0 WRITE_RC=0" ] || fail "$name: marker '$(cat "$work/mark" 2>/dev/null)'"
	check_end "$name"
done
[ ! -e "$work/canary1" ] && [ ! -e "$work/canary2" ] || fail "a command in an image name ran"

if [ "$fails" -ne 0 ]; then
	echo "flash_job: $fails failed"
	exit 1
fi
echo "flash_job: all passed"
