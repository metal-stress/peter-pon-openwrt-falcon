#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# pages_id.sh PATH... — one short identifier of the files and of the files under the directories given: the first 12 hex digits of
# a SHA-256 over each PATH's name and, for a file, its content's SHA-256; for a directory, in a fixed order, every file's path
# inside it with its content's SHA-256 (a symbolic link: its target, never followed). Two trees whose files differ in one byte, one
# name or one link give two identifiers; the same files give the same one on any host and in any place on disk.
# The omci-utils-ng package writes it into /etc/peterpon_release as PETERPON_PAGES_ID from the page files the image ships
# (package/luci-app-gpon/htdocs, package/luci-overrides), and LuCI adds it to every page script's and style's URL, so a
# browser fetches the new ones after an upgrade even when the release label and the build date are the same.
# Prints the identifier and a line break.
# pages_id.sh --add-to RELEASE PATH... — a dot and the identifier are added to the PETERPON_PAGES_ID of that release file instead:
# the documents the pages fetch, which exist only once the package is built.
# rc 2: a PATH that is no file and no directory, a RELEASE without the key, or no SHA-256 program (sha256sum, or OpenWrt's mkhash).
rel=
[ "$1" != --add-to ] || { rel=$2; shift 2; }
[ $# -gt 0 ] || { echo "pages_id: usage: pages_id.sh [--add-to RELEASE] PATH..." >&2; exit 2; }
for d in "$@"; do
	[ -d "$d" ] || [ -f "$d" ] || { echo "pages_id: no such file or directory: $d" >&2; exit 2; }
done
if command -v sha256sum >/dev/null 2>&1; then
	sha() { sha256sum | cut -d' ' -f1; }
elif command -v mkhash >/dev/null 2>&1; then
	sha() { mkhash sha256; }
else
	echo "pages_id: no sha256sum or mkhash on PATH" >&2
	exit 2
fi
id=$(for d in "$@"; do
	[ -d "$d" ] || { printf 'file %s %s\n' "${d##*/}" "$(sha < "$d")"; continue; }
	printf 'dir %s\n' "${d##*/}"
	( cd "$d" && find . \( -type f -o -type l \) -print | LC_ALL=C sort | while IFS= read -r f; do
		if [ -L "$f" ]; then
			printf '%s link %s\n' "$f" "$(readlink "$f")"
		else
			printf '%s %s\n' "$f" "$(sha < "$f")"
		fi
	done )
done | sha | cut -c1-12)
[ -n "$rel" ] || { echo "$id"; exit 0; }
grep -q '^PETERPON_PAGES_ID="[^"]*"$' "$rel" || { echo "pages_id: $rel states no PETERPON_PAGES_ID" >&2; exit 2; }
sed -i "s/^\(PETERPON_PAGES_ID=\"[^\"]*\)\"\$/\1.$id\"/" "$rel"
