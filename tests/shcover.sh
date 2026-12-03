#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 The freebsd-rpi-bt authors
#
# Line coverage of shell scripts, from bash's execution trace:
#   sh shcover.sh builddir minPercent testfile... -- scriptfile...
# Runs each test file with SHCOVER_DIR=builddir (tests/sh/bt-stubs.sh then
# runs the script under test with bash --posix -x and writes the trace
# there), then prints one line per script file: the executable lines hit,
# the total, the percentage and the lines never run.  An executable line is
# a line that holds a command: blank lines, comments, then/else/do/fi/done/
# esac, "}", function headers, case labels without a command, here-document
# bodies and the inside of multi-line quotes do not count.  Exits non-zero
# when a file is below minPercent.  Skips with a message (status 0) when
# there is no bash on this host.
set -u
here=$(cd "$(dirname "$0")" && pwd)
dir=$1
min=$2
shift 2
tests=
while [ $# -gt 0 ] && [ "$1" != -- ]; do
	tests="$tests $1"
	shift
done
[ $# -eq 0 ] || shift

if ! command -v bash > /dev/null 2>&1; then
	echo "shcover: no bash on this host, shell coverage skipped"
	exit 0
fi
rm -rf "$dir"
mkdir -p "$dir"
dir=$(cd "$dir" && pwd)
for t in $tests; do
	SHCOVER_DIR=$dir sh "$t" > /dev/null || {
		echo "shcover: $t failed under bash -x" >&2
		exit 1
	}
done
cat "$dir"/trace.* 2> /dev/null | grep -o '@@[^@]*@@' | sed 's/^@@//; s/@@$//' | sort -u > "$dir/hits"

status=0
for f in "$@"; do
	base=$(basename "$f")
	# executable lines of the file, one number per line
	awk -f "$here/shcover.awk" "$f" > "$dir/exec.$base"
	total=$(wc -l < "$dir/exec.$base" | tr -d ' ')
	grep "^[^:]*$base:" "$dir/hits" | sed 's/.*://' | sort -n -u > "$dir/hit.$base"
	missing=$(awk 'NR == FNR { h[$1] = 1; next } !($1 in h) { printf "%s ", $1 }' "$dir/hit.$base" "$dir/exec.$base")
	nMiss=$(printf '%s\n' "$missing" | wc -w | tr -d ' ')
	hit=$((total - nMiss))
	pct=$(awk -v h="$hit" -v t="$total" 'BEGIN { printf "%.1f", t ? 100 * h / t : 100 }')
	verdict=ok
	if ! awk -v p="$pct" -v m="$min" 'BEGIN { exit !(p + 0 >= m + 0) }'; then
		verdict="BELOW $min%"
		status=1
	fi
	printf '%-18s %7s%%  (%s of %s lines, min %s%%) %s\n' "$base" "$pct" "$hit" "$total" "$min" "$verdict"
	[ -z "$missing" ] || printf '    not run: %s\n' "$missing"
done
exit $status
