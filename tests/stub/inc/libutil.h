/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 The freebsd-rpi-bt authors
 *
 * Host stand-in for FreeBSD's <libutil.h>: pidfile(3) only.
 */

#ifndef _LIBUTIL_H_
#define _LIBUTIL_H_

#include <sys/types.h>

struct pidfh;
struct pidfh *pidfile_open(const char *, mode_t, pid_t *);
int pidfile_write(struct pidfh *);
int pidfile_remove(struct pidfh *);

#endif
