/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 The freebsd-rpi-bt authors
 *
 * Host stand-in for FreeBSD's <sys/linker.h>: kldfind(2) and kldload(2).
 */

#ifndef _SYS_LINKER_H_
#define _SYS_LINKER_H_

int kldfind(const char *);
int kldload(const char *);

#endif
