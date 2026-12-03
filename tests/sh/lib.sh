# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 The freebsd-rpi-bt authors
#
# Shared helpers of the shell tests; sourced, never run.  A test file sets
# NAME, calls setup, then check/expect and finally finish.

REPO=$(cd "$(dirname "$0")/../.." && pwd)
fails=0
total=0

# pass|fail description: count and print one result line.
check() {
	total=$((total + 1))
	if [ "$1" = ok ]; then
		echo "ok   $NAME: $2"
	else
		echo "FAIL $NAME: $2"
		fails=$((fails + 1))
	fi
}

# expectEq description expected actual
expectEq() {
	if [ "$2" = "$3" ]; then check ok "$1"; else
		check fail "$1"
		printf '       expected: %s\n       actual:   %s\n' "$2" "$3"
	fi
}

# expectIn description file fixed-text: the file contains the text.
expectIn() {
	if grep -qF -- "$3" "$2"; then check ok "$1"; else
		check fail "$1 (missing: $3)"
	fi
}

# expectNotIn description file fixed-text
expectNotIn() {
	if grep -qF -- "$3" "$2"; then check fail "$1 (found: $3)"; else
		check ok "$1"
	fi
}

# expectStatus description expected actual
expectStatus() {
	expectEq "$1 (exit status)" "$2" "$3"
}

# finish: exit non-zero if anything failed.
finish() {
	[ "$fails" -eq 0 ]
	exit $?
}

# mktmp: a private work directory removed at exit; sets WORK.
mktmp() {
	WORK=$(mktemp -d)
	trap 'rm -rf "$WORK"' EXIT
}

# toolbox DIR tool...: DIR with symlinks to the named host tools only, so
# that a test controls which commands a script can find on PATH.
toolbox() {
	_dir=$1
	shift
	mkdir -p "$_dir"
	for _t in "$@"; do
		ln -sf "$(command -v "$_t")" "$_dir/$_t"
	done
}
