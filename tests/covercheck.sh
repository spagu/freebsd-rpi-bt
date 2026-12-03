#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 The freebsd-rpi-bt authors
#
# Check line coverage per file with gcov and print one line per file.
#   sh covercheck.sh builddir minPercent name...
# Each name is an object built as builddir/name.o (so builddir/name.gcda).
# Exits non-zero when any file is below minPercent or has no coverage data.
set -u
dir=$1
min=$2
shift 2
status=0
for name in "$@"; do
	pct=$(gcov -n -o "$dir" "$dir/$name.gcda" 2>/dev/null | awk -v n="$name" '
		/^File / { inSrc = ($0 ~ "/" n "\\.c\x27$") }
		/^Lines executed:/ && inSrc {
			sub(/^Lines executed:/, "");
			sub(/%.*/, "");
			print; exit
		}')
	if [ -z "$pct" ]; then
		printf '%-18s no coverage data\n' "$name.c"
		status=1
		continue
	fi
	verdict=ok
	if ! awk -v p="$pct" -v m="$min" 'BEGIN { exit !(p + 0 >= m + 0) }'; then
		verdict="BELOW $min%"
		status=1
	fi
	printf '%-18s %7s%%  (min %s%%) %s\n' "$name.c" "$pct" "$min" "$verdict"
done
exit $status
