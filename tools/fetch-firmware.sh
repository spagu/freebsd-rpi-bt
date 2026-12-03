#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 The freebsd-rpi-bt authors
#
# Get the patch files of the Bluetooth radios and verify their SHA-256
# sums against tools/firmware.list.  A file is taken from firmware/ in
# this repository when it is there and its sum matches; otherwise it is
# downloaded from the original repository at the commit named in the list
# and used only if the sum then matches.  A bad sum is an error and the
# file is not used.  Licences: firmware/README.md.
#
#   tools/fetch-firmware.sh [-i] [-d destdir]
#
#   -i          also install the verified files, flat, with the licence
#               file, into destdir
#   -d destdir  install directory (default /usr/local/share/rpibt/firmware)
#
# Needs sha256(1) or sha256sum; fetch(1) or curl only for a missing file.

set -eu

TOOLS=$(cd "$(dirname "$0")" && pwd)
ROOT=$(dirname "$TOOLS")
LIST=$TOOLS/firmware.list
LOCAL=$ROOT/firmware
LICENCE=LICENCE.cypress
DEST=/usr/local/share/rpibt/firmware
INSTALL=0

# Print the usage text (the header above) and exit with status 2.
usage() {
	sed -n '13,19p' "$0" | sed 's/^# \{0,1\}//' >&2
	exit 2
}

# download URL FILE: fetch(1) if there is one, else curl.
download() {
	if command -v fetch >/dev/null 2>&1; then
		fetch -q -o "$2" "$1"
	elif command -v curl >/dev/null 2>&1; then
		curl -fsSL -o "$2" "$1"
	else
		echo "fetch-firmware: neither fetch nor curl found" >&2
		return 1
	fi
}

# sha256of FILE: the SHA-256 of a file, hex only.
sha256of() {
	if command -v sha256 >/dev/null 2>&1; then
		sha256 -q "$1"
	elif command -v sha256sum >/dev/null 2>&1; then
		sha256sum "$1" | cut -d' ' -f1
	else
		echo "fetch-firmware: neither sha256 nor sha256sum found" >&2
		return 1
	fi
}

# verified FILE SUM: true if FILE exists and has the SHA-256 SUM.
verified() {
	[ -f "$1" ] && [ "$(sha256of "$1")" = "$2" ]
}

# obtain PATH SUM COMMIT: make firmware/PATH exist and verify; no output
# on success, a message and non-zero status otherwise.
obtain() {
	_path=$1 _sum=$2 _commit=$3
	_file=$LOCAL/$_path
	if verified "$_file" "$_sum"; then
		echo "ok $_path (firmware/)"
		return 0
	fi
	_url=https://raw.githubusercontent.com/RPi-Distro/bluez-firmware/$_commit/debian/firmware/$_path
	mkdir -p "$(dirname "$_file")"
	_part=$_file.part
	rm -f "$_part"
	echo "downloading $_url"
	if ! download "$_url" "$_part"; then
		rm -f "$_part"
		echo "fetch-firmware: download failed: $_path" >&2
		return 1
	fi
	if ! verified "$_part" "$_sum"; then
		rm -f "$_part"
		echo "fetch-firmware: checksum mismatch, file not used: $_path" >&2
		return 1
	fi
	mv "$_part" "$_file"
	echo "ok $_path (downloaded)"
}

# install FILE NAME: copy a verified file into the install directory.
install_file() {
	cp "$1" "$DEST/$2"
	chmod 0444 "$DEST/$2"
	echo "installed $DEST/$2"
}

while getopts "id:" opt; do
	case $opt in
	i) INSTALL=1 ;;
	d) DEST=$OPTARG ;;
	*) usage ;;
	esac
done
shift $((OPTIND - 1))
[ $# -eq 0 ] || usage

[ -r "$LIST" ] || { echo "fetch-firmware: cannot read $LIST" >&2; exit 1; }
COMMIT=$(awk '$1 == "commit" { print $2 }' "$LIST")
[ -n "$COMMIT" ] || { echo "fetch-firmware: no commit line in $LIST" >&2; exit 1; }

# Entries: "subversion path size sum", comments and the commit line skipped.
ENTRIES=$(awk '$1 !~ /^#/ && $1 != "commit" && NF >= 4 { print $2, $4 }' "$LIST")
[ -n "$ENTRIES" ] || { echo "fetch-firmware: no files in $LIST" >&2; exit 1; }

failed=0
while read -r path sum; do
	obtain "$path" "$sum" "$COMMIT" || failed=1
done <<EOT
$ENTRIES
EOT
[ "$failed" -eq 0 ] || exit 1

if [ "$INSTALL" -eq 1 ]; then
	mkdir -p "$DEST"
	while read -r path sum; do
		install_file "$LOCAL/$path" "$(basename "$path")"
	done <<EOT
$ENTRIES
EOT
	install_file "$LOCAL/$LICENCE" "$LICENCE"
fi
