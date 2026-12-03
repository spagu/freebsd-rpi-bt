/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 The freebsd-rpi-bt authors
 *
 * Kernel side of the rpibtaux shim; see auxshimapi.h for what it proves.
 * Every sys/, machine/ and dev/ofw/ header of this directory includes this
 * file.  Prototypes follow FreeBSD 15.1 as far as rpibtaux.c uses them.
 */

#ifndef AUXSHIM_H
#define AUXSHIM_H

#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>

#include "auxshimapi.h"

#ifndef nitems
#define nitems(x)	(sizeof((x)) / sizeof((x)[0]))
#endif
#define __unused	__attribute__((unused))

extern int cold;
int testenv(const char *name);
int shimGetenvInt(const char *name, int *data);
#define TUNABLE_INT_FETCH(path, var)	shimGetenvInt((path), (var))
int shimPrintf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
#define printf	shimPrintf

/* sysctl: declarations only. */
#define OID_AUTO	(-1)
#define CTLFLAG_RD	0x80000000
#define CTLFLAG_MPSAFE	0x00040000
#define CTLFLAG_RDTUN	CTLFLAG_RD
#define SYSCTL_NODE(parent, nbr, name, access, handler, descr)		\
	extern int shimSysctlNode_##name
#define SYSCTL_INT(parent, nbr, name, access, ptr, val, descr)		\
	int *shimSysctl_##name = (ptr)

/* Modules. */
typedef struct module *module_t;
typedef int (*modeventhand_t)(module_t, int, void *);
typedef struct moduledata {
	const char *name;
	modeventhand_t evhand;
	void *priv;
} moduledata_t;
enum { MOD_LOAD, MOD_UNLOAD, MOD_SHUTDOWN, MOD_QUIESCE };
#define SI_SUB_DRIVERS	0x3100000
#define SI_ORDER_FIRST	0
#define DECLARE_MODULE(name, data, sub, order)				\
	moduledata_t *shimModule = &(data)
#define MODULE_VERSION(name, version)

/* bus_space. */
typedef void *bus_space_tag_t;
typedef uintptr_t bus_space_handle_t;
typedef size_t bus_size_t;
uint32_t bus_space_read_4(bus_space_tag_t t, bus_space_handle_t h,
    bus_size_t o);
void bus_space_write_4(bus_space_tag_t t, bus_space_handle_t h,
    bus_size_t o, uint32_t v);
void bus_space_unmap(bus_space_tag_t t, bus_space_handle_t h, bus_size_t s);

/* Open firmware. */
typedef uint32_t phandle_t;
phandle_t OF_finddevice(const char *path);
ssize_t OF_getprop(phandle_t node, const char *name, void *buf, size_t len);
int OF_decode_addr(phandle_t dev, int regno, bus_space_tag_t *tag,
    bus_space_handle_t *handle, bus_size_t *size);
phandle_t ofw_bus_find_compatible(phandle_t node, const char *compat);
int ofw_bus_node_status_okay(phandle_t node);

#endif /* AUXSHIM_H */
