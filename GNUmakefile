# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 The freebsd-rpi-bt authors
#
# Read by GNU make only (BSD make ignores this file and reads Makefile).
# On Linux and other hosts with GNU make the host tests run from here;
# everything else in Makefile needs BSD make (bmake, or make on FreeBSD).

.PHONY: help test coverage clean

help:
	@echo "GNU make: host tests only; the other targets need BSD make (FreeBSD make or bmake)"
	@echo "make test       host tests of the kernel-independent code"
	@echo "make coverage   host tests with per-file coverage"
	@echo "make clean      remove host test output"

test coverage clean:
	$(MAKE) -C tests $@

# Any other target of Makefile: say why it is not served here.
%::
	@echo "make $@ needs BSD make (FreeBSD make or bmake); GNU make serves test, coverage, clean" >&2
	@exit 2
