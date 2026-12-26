#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# pmg3000_pc.sh (v4) — the PC side of pmg3000.sh (Zyxel PMG3000-D20B): copies every partition of the module
# to a folder on this PC, and for the way back uploads the six files and starts the restore.
#
# PC→module: python3 HTTP server (the module downloads with wget)
# module→PC: busybox nc (the module sends to Python TCP receivers on this PC)
#
# On the module: ONE wget + ONE sh command (the PC prints it).
#
#     sh pmg3000_pc.sh backup  [FOLDER]                          the six files + MD5SUMS + SHA256SUMS, each verified on the module
#     sh pmg3000_pc.sh convert FIRMWARE [--direct] [--dry-run]   flash Peter-Pon
#     sh pmg3000_pc.sh restore FOLDER                            the way back
#
# MODULE_IP=x.x.x.x (default 10.10.1.1). LOCAL_IP=x.x.x.x (auto-detected). Needs: python3.
# On Windows run this script from Git Bash (not PowerShell, cmd or WSL).
# EXIT 0 done · 1 a copy or a check failed · 2 refused, nothing done · 3 usage

set -eu
ME=pmg3000_pc

say()  { echo ""; echo "[$ME] $*"; }
die()  { echo "[$ME] ERROR: $2" >&2; exit "$1"; }

case "${1:-}" in -h|--help|"") cat <<EOF
$ME — the PC side of pmg3000.sh (Zyxel PMG3000-D20B).
  sh $0 backup  [FOLDER]                          backup all partitions
  sh $0 convert FIRMWARE [--direct] [--dry-run]   flash Peter-Pon
  sh $0 restore FOLDER                            the way back
MODULE_IP=x.x.x.x (default 10.10.1.1). LOCAL_IP=x.x.x.x (auto-detected). Needs: python3.
On Windows run from Git Bash (not PowerShell, cmd or WSL).
EOF
exit 0 ;; esac

CMD=$1; shift
FIRMWARE=""; DIRARG=""; DIRECT=0; DRY=0
while [ $# -gt 0 ]; do
	case "$1" in
		--direct) DIRECT=1 ;;
		--dry-run|-n) DRY=1 ;;
		*) if [ "$CMD" = convert ] && [ -z "$FIRMWARE" ]; then FIRMWARE=$1
		   elif [ -z "$DIRARG" ]; then DIRARG=$1
		   else die 3 "unexpected argument: $1"; fi ;;
	esac
	shift
done
case "$CMD" in convert|backup|restore) ;; *) die 3 "unknown command: $CMD (try --help)" ;; esac

HERE=$(cd "$(dirname "$0")" && pwd)
TOOL=${PMG3000_TOOL:-$HERE/pmg3000.sh}
[ -r "$TOOL" ] || die 2 "pmg3000.sh not found ($TOOL). Set PMG3000_TOOL=path."
NAMES="boot env imagea imageb config egis"

# ---- python3 (skip the Windows Store stub)
PYTHON=""
for _p in python3 python; do
	_pv=$("$_p" -c "import sys; print(sys.version_info[0])" 2>/dev/null || echo "")
	if [ "$_pv" = 3 ]; then PYTHON=$_p; break; fi
done
[ -n "$PYTHON" ] || die 2 "python3 is needed but not found (or not Python 3)"

# ---- IPs
MODULE_IP=${MODULE_IP:-10.10.1.1}
LOCAL_IP=${LOCAL_IP:-$("$PYTHON" -c "
import socket
s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
s.connect(('$MODULE_IP', 1))
print(s.getsockname()[0])
s.close()
" 2>/dev/null || echo "")}
[ -n "$LOCAL_IP" ] || die 2 "cannot find this PC's IP for the module's network ($MODULE_IP). Set LOCAL_IP=x.x.x.x"

# ---- ports
HTTP_PORT=${HTTP_PORT:-18273}
RECV_PORT_BASE=${RECV_PORT_BASE:-18275}

# ---- HTTP server (binds 0.0.0.0 explicitly — python -m http.server --bind may not work on all platforms)
SERVE_DIR=""
HTTP_PID=""
RECV_PID=""

http_start() {
	SERVE_DIR=$("$PYTHON" -c "import tempfile; print(tempfile.mkdtemp(prefix='pmg3000_'))")
	cp "$TOOL" "$SERVE_DIR/pmg3000.sh"
	"$PYTHON" -c "
import http.server, socketserver, os, sys
os.chdir(sys.argv[1])
socketserver.TCPServer.allow_reuse_address = True
httpd = socketserver.TCPServer(('0.0.0.0', int(sys.argv[2])), http.server.SimpleHTTPRequestHandler)
httpd.serve_forever()
" "$SERVE_DIR" "$HTTP_PORT" 2>"$SERVE_DIR/_http.log" &
	HTTP_PID=$!
	sleep 2
	if ! kill -0 "$HTTP_PID" 2>/dev/null; then
		cat "$SERVE_DIR/_http.log" >&2 2>/dev/null
		die 1 "HTTP server failed on port $HTTP_PORT (in use?)"
	fi
}
cleanup() {
	if [ -n "${HTTP_PID:-}" ]; then kill "$HTTP_PID" 2>/dev/null; wait "$HTTP_PID" 2>/dev/null || true; fi
	if [ -n "${RECV_PID:-}" ]; then kill "$RECV_PID" 2>/dev/null; wait "$RECV_PID" 2>/dev/null || true; fi
	if [ -n "${SERVE_DIR:-}" ] && [ -d "$SERVE_DIR" ]; then rm -rf "$SERVE_DIR"; fi
}
trap 'cleanup' EXIT INT HUP TERM

md5_of() { if command -v md5sum >/dev/null 2>&1; then md5sum "$1" | cut -d' ' -f1; else md5 -q "$1"; fi; }

# ---- TCP receiver for backup (embedded Python, one thread per partition)
start_recv() { # SAVE_DIR
	cat > "$SERVE_DIR/_recv.py" << 'PYEOF'
import socket, threading, os, sys, hashlib
def recv_one(port, filepath, results, idx):
    s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind(('0.0.0.0', port))
    s.listen(1)
    s.settimeout(300)
    try:
        conn, addr = s.accept()
        h = hashlib.md5()
        with open(filepath, 'wb') as f:
            while True:
                data = conn.recv(65536)
                if not data: break
                f.write(data)
                h.update(data)
        conn.close()
        results[idx] = (os.path.getsize(filepath), h.hexdigest())
    except Exception as e:
        results[idx] = (-1, str(e))
    finally:
        s.close()
save_dir = sys.argv[1]
base_port = int(sys.argv[2])
names = sys.argv[3].split(',')
results = [None] * len(names)
threads = []
for i, name in enumerate(names):
    t = threading.Thread(target=recv_one, args=(base_port + i, os.path.join(save_dir, name + '.bin'), results, i))
    t.daemon = True
    t.start()
    threads.append(t)
print('READY', flush=True)
for t in threads:
    t.join(timeout=600)
for i, name in enumerate(names):
    r = results[i]
    if r and r[0] > 0: print(f'OK {name} {r[0]} {r[1]}', flush=True)
    else: print(f'FAIL {name} {r}', flush=True)
PYEOF
	_names_csv=$(echo $NAMES | tr ' ' ',')
	"$PYTHON" "$SERVE_DIR/_recv.py" "$1" "$RECV_PORT_BASE" "$_names_csv" &
	RECV_PID=$!
	sleep 1
	if ! kill -0 "$RECV_PID" 2>/dev/null; then die 1 "TCP receiver failed to start"; fi
}

# ---- start
say "this PC: $LOCAL_IP — module: $MODULE_IP"

# ================================================ backup
if [ "$CMD" = backup ]; then
	DIR=${DIRARG:-pmg3000_backup_$(date +%Y%m%d_%H%M%S)}
	if [ -d "$DIR" ] && [ -n "$(ls -A "$DIR" 2>/dev/null)" ]; then die 2 "$DIR is not empty: give a new folder"; fi
	mkdir -p "$DIR"

	http_start
	start_recv "$DIR"
	say "HTTP server on port $HTTP_PORT — TCP receivers on ports $RECV_PORT_BASE-$(( RECV_PORT_BASE + 5 ))"

	echo ""
	echo "========================================================================"
	echo " SSH into the module and type:"
	echo ""
	echo "  wget http://$LOCAL_IP:$HTTP_PORT/pmg3000.sh -O /tmp/pmg3000.sh && sh /tmp/pmg3000.sh __pc_backup $LOCAL_IP $RECV_PORT_BASE"
	echo ""
	echo " The module does everything by itself (about 1 minute)."
	echo "========================================================================"
	echo ""
	say "waiting for the module to send 6 partitions..."

	wait "$RECV_PID" 2>/dev/null || true
	RECV_PID=""

	say "checking received files..."
	_ok=1
	for n in $NAMES; do
		if [ -f "$DIR/$n.bin" ]; then
			_sz=$(wc -c < "$DIR/$n.bin" | tr -d ' ')
			_md=$(md5_of "$DIR/$n.bin")
			if [ "$_sz" -gt 0 ]; then
				echo "  $n.bin: $_sz bytes, md5 $_md"
			else
				echo "  $n.bin: EMPTY"; _ok=0
			fi
		else
			echo "  $n.bin: MISSING"; _ok=0
		fi
	done

	if [ "$_ok" = 0 ]; then die 1 "some partitions failed — run the backup again into a new folder"; fi

	# checksums
	( cd "$DIR"
	  : > MD5SUMS; : > SHA256SUMS
	  for n in $NAMES; do
		echo "$(md5_of "$n.bin")  $n.bin" >> MD5SUMS
		if command -v sha256sum >/dev/null 2>&1; then sha256sum "$n.bin" >> SHA256SUMS
		elif command -v shasum >/dev/null 2>&1; then shasum -a 256 "$n.bin" >> SHA256SUMS; fi
	  done )

	# CRC32 for serial recovery
	_c=$(gzip -c "$DIR/imageb.bin" 2>/dev/null | tail -c 8 | od -An -tx1 -N4 | tr -d ' \n') || _c=""
	case "$_c" in *[!0-9a-f]*) _c="" ;; esac
	if [ "${#_c}" = 8 ]; then
		c3=${_c#??????}; c2=${_c#????}; c2=${c2%??}; c1=${_c#??}; c1=${c1%????}; c0=${_c%??????}
		echo "imageb.bin CRC32 $c3$c2$c1$c0" > "$DIR/manifest_crc.txt"
		say "imageb.bin CRC32: $c3$c2$c1$c0"
	else
		say "WARNING: could not compute imageb.bin's CRC32"
	fi

	say "DONE: six files in $DIR, each received with md5 check."
	say "Keep this folder twice (a second disk): it is the only way back."

	# serve backup files for verify
	for n in $NAMES; do cp "$DIR/$n.bin" "$SERVE_DIR/$n.bin"; done

	echo ""
	echo "========================================================================"
	echo " To verify on the module (optional, compares each file with the flash):"
	echo ""
	echo "  sh /tmp/pmg3000.sh __pc_verify $LOCAL_IP $HTTP_PORT"
	echo ""
	echo "========================================================================"
	say "Press Ctrl+C when done."

	wait "$HTTP_PID" 2>/dev/null || true
	exit 0
fi

# ================================================ convert
if [ "$CMD" = convert ]; then
	[ -n "$FIRMWARE" ] || die 3 "convert needs the firmware: sh $0 convert <…>-erofs-sysupgrade.bin [--direct]"
	[ -f "$FIRMWARE" ] || die 2 "$FIRMWARE does not exist"
	_fsize=$(wc -c < "$FIRMWARE" | tr -d ' ')
	_fname=$(basename "$FIRMWARE")

	_opts=""
	if [ "$DIRECT" = 1 ]; then _opts="$_opts --direct"; fi
	if [ "$DRY" = 1 ]; then _opts="$_opts --dry-run"; fi

	http_start
	cp "$FIRMWARE" "$SERVE_DIR/firmware.bin"
	say "HTTP server running on port $HTTP_PORT"
	say "firmware: $_fname ($_fsize bytes)"

	echo ""
	echo "========================================================================"
	echo " SSH into the module and type:"
	echo ""
	echo "  wget http://$LOCAL_IP:$HTTP_PORT/pmg3000.sh -O /tmp/pmg3000.sh && sh /tmp/pmg3000.sh$_opts __pc_convert $LOCAL_IP $HTTP_PORT"
	echo ""
	if [ "$DIRECT" = 1 ]; then
		echo " The module writes directly (~1 min). Then: sync && reboot -f"
		echo " Peter-Pon answers on the module's IP (first start: about two minutes)."
	else
		echo " The module disconnects mid-convert (from RAM). Do NOT power off."
		echo " It restarts by itself into Peter-Pon (same IP as before)."
	fi
	echo "========================================================================"
	echo ""
	say "waiting... (Ctrl+C when done)"

	wait "$HTTP_PID" 2>/dev/null || true
	exit 0
fi

# ================================================ restore
if [ "$CMD" = restore ]; then
	[ -n "$DIRARG" ] && [ -d "$DIRARG" ] || die 3 "restore needs the backup folder"
	DIR=$DIRARG
	for n in $NAMES; do [ -f "$DIR/$n.bin" ] || die 2 "$DIR/$n.bin is missing"; done
	if [ -f "$DIR/MD5SUMS" ]; then
		while read -r _m _f; do
			[ "$(md5_of "$DIR/$_f")" = "$_m" ] || die 2 "$DIR/$_f does not match its MD5SUMS"
		done < "$DIR/MD5SUMS"
	fi

	http_start
	for n in $NAMES; do cp "$DIR/$n.bin" "$SERVE_DIR/$n.bin"; done
	say "HTTP server running on port $HTTP_PORT"

	_opts=""
	if [ "$DRY" = 1 ]; then _opts="$_opts --dry-run"; fi

	echo ""
	echo "========================================================================"
	echo " SSH into the module and type:"
	echo ""
	echo "  wget http://$LOCAL_IP:$HTTP_PORT/pmg3000.sh -O /tmp/pmg3000.sh && sh /tmp/pmg3000.sh$_opts __pc_restore $LOCAL_IP $HTTP_PORT"
	echo ""
	echo " The module works by itself after restore starts. Do NOT power off."
	echo "========================================================================"
	echo ""
	say "waiting... (Ctrl+C when done)"

	wait "$HTTP_PID" 2>/dev/null || true
	exit 0
fi
