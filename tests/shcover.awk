# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 The freebsd-rpi-bt authors
#
# The executable lines of a shell script, one line number per output line
# (used by shcover.sh).  A line counts when it holds a command: blank lines,
# comments, then/else/do/fi/done/esac, "}", function headers, case labels
# without a command, here-document bodies, continuation lines and the inside
# of multi-line quotes do not.

# scan(line): update q, the quote left open at the end of the line ("" if none).
function scan(line,   i, c, n) {
	n = length(line)
	for (i = 1; i <= n; i++) {
		c = substr(line, i, 1)
		if (q == "") {
			if (c == "\\") i++
			else if (c == "\"" || c == "'") q = c
			else if (c == "#" && (i == 1 || substr(line, i - 1, 1) ~ /[ \t]/)) return
		} else if (q == "\"" && c == "\\") i++
		else if (c == q) q = ""
	}
}

BEGIN { here = ""; q = ""; cont = 0 }

{
	if (here != "") { if ($0 == here) here = ""; next }
	wasOpen = (q != "")
	scan($0)
	if (wasOpen) next
	t = $0
	sub(/^[ \t]+/, "", t)
	sub(/[ \t]+$/, "", t)
	if (t == "" || t ~ /^#/) next
	if (cont) { cont = (t ~ /\\$/); next }
	if (match(t, /<< *['"]?[A-Za-z_]+/)) {
		here = substr(t, RSTART, RLENGTH)
		gsub(/<< *|['"]/, "", here)
	}
	cont = (t ~ /\\$/)
	if (t ~ /^(fi|done|esac|else|then|do|\{|\}|;;)( |$)/) next
	if (t ~ /^[^ ]*\)$/ || t ~ /\) *;;$/) next
	if (t ~ /\(\) \{$/) next
	print NR
}
