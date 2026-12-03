#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 The freebsd-rpi-bt authors
#
# tools/firmware.list against firmware/: every entry is present with the
# listed size and SHA-256, every .hcd file is listed, the table is well
# formed.
#   sh tests/sh/test_firmware_list.sh

NAME=firmware.list
. "$(dirname "$0")/lib.sh"
LIST=$REPO/tools/firmware.list

entries=$(awk '$1 !~ /^#/ && $1 != "commit" && NF >= 4 { print $1, $2, $3, $4 }' "$LIST")
expectEq "commit line is a 40 digit hash" 1 \
    "$(awk '$1 == "commit" && $2 ~ /^[0-9a-f]{40}$/' "$LIST" | wc -l | tr -d ' ')"
[ -n "$entries" ] && check ok "list has entries" || check fail "list has entries"

listed=""
while read -r sub path size sum; do
	f=$REPO/firmware/$path
	[ -f "$f" ] && check ok "$path present" || { check fail "$path present"; continue; }
	expectEq "$path size" "$size" "$(wc -c < "$f" | tr -d ' ')"
	expectEq "$path sha256" "$sum" "$(sha256sum "$f" | cut -d' ' -f1)"
	case $sub in
	[0-9a-f][0-9a-f][0-9a-f][0-9a-f]) check ok "$path subversion $sub is 4 hex digits" ;;
	*) check fail "$path subversion $sub is 4 hex digits" ;;
	esac
	listed="$listed $path"
done <<EOT
$entries
EOT

for f in "$REPO"/firmware/*/*.hcd "$REPO"/firmware/*.hcd; do
	[ -f "$f" ] || continue
	rel=${f#"$REPO"/firmware/}
	case " $listed " in
	*" $rel "*) check ok "$rel is listed" ;;
	*) check fail "$rel is listed" ;;
	esac
done

dups=$(echo "$entries" | awk '{ print $1 }' | sort | uniq -d)
expectEq "no duplicate subversions" "" "$dups"
[ -f "$REPO/firmware/LICENCE.cypress" ] && check ok "licence file present" ||
    check fail "licence file present"
finish
