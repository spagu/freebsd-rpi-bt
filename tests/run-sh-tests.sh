#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 The freebsd-rpi-bt authors
#
# Run every tests/sh/test_*.sh; one line per test, non-zero on any failure.
#   sh run-sh-tests.sh
set -u
here=$(cd "$(dirname "$0")" && pwd)
status=0
for t in "$here"/sh/test_*.sh; do
	sh "$t" || status=1
done
exit $status
