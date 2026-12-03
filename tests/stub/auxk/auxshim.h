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
#include <stdbool.h>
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

/* sysctl: declarations, and one handler the test calls. */
#define OID_AUTO	(-1)
#define CTLFLAG_RD	0x80000000
#define CTLFLAG_WR	0x40000000
#define CTLFLAG_RW	(CTLFLAG_RD | CTLFLAG_WR)
#define CTLFLAG_MPSAFE	0x00040000
#define CTLFLAG_RDTUN	CTLFLAG_RD
#define CTLTYPE_INT	2
struct sysctl_oid;
struct sysctl_req {
	void *oldptr;		/* where a read puts the value, or NULL */
	const void *newptr;	/* the value written, or NULL */
};
/* arg1 and arg2 marked unused: the kernel builds without -Wextra. */
#define SYSCTL_HANDLER_ARGS	struct sysctl_oid *oidp,		\
	void *arg1 __unused, intptr_t arg2 __unused, struct sysctl_req *req
typedef int shimSysctlHandler(SYSCTL_HANDLER_ARGS);
#define SYSCTL_NODE(parent, nbr, name, access, handler, descr)		\
	extern int shimSysctlNode_##name
#define SYSCTL_INT(parent, nbr, name, access, ptr, val, descr)		\
	int *shimSysctl_##name = (ptr)
#define SYSCTL_PROC(parent, nbr, name, access, ptr, arg, handler, fmt,	\
    descr)								\
	shimSysctlHandler *shimSysctlProc_##name = (handler)
int sysctl_handle_int(struct sysctl_oid *oidp, void *arg1, intptr_t arg2,
    struct sysctl_req *req);

/* Locks: depth counters, checked by the test. */
struct mtx {
	int *depth;
};
void mtx_lock_spin(struct mtx *m);
void mtx_unlock_spin(struct mtx *m);
void bus_topo_lock(void);
void bus_topo_unlock(void);

/* tty: the flags the module reads, and its lock. */
#define TF_GONE		0x00004
#define TF_OPENED_IN	0x00008
#define TF_OPENED_OUT	0x00010
#define TF_OPENED_CONS	0x00020
#define TF_OPENED	(TF_OPENED_IN | TF_OPENED_OUT | TF_OPENED_CONS)
#define TF_OPENCLOSE	0x00080
struct tty {
	unsigned t_flags;
	struct mtx *t_mtx;
};
void tty_lock(struct tty *tp);
void tty_unlock(struct tty *tp);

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

/* uart(4): the fields of struct uart_softc the module reads. */
struct uart_class {
	const char *name;
};
struct uart_bas {
	bus_space_tag_t bst;
	bus_space_handle_t bsh;
};
struct uart_devinfo;
struct uart_softc {
	struct uart_class *sc_class;
	struct uart_bas sc_bas;
	struct mtx *sc_hwmtx;
	bool sc_leaving:1;
	bool sc_opened:1;
	struct uart_devinfo *sc_sysdev;
	union {
		struct {
			struct tty *tp;
		} u_tty;
	} sc_u;
};

/* newbus. */
typedef struct shimDevice *device_t;
typedef struct shimDevclass *devclass_t;
devclass_t devclass_find(const char *name);
int devclass_get_maxunit(devclass_t dc);
device_t devclass_get_device(devclass_t dc, int unit);
int device_is_attached(device_t dev);
void *device_get_softc(device_t dev);

/* Open firmware. */
typedef uint32_t phandle_t;
phandle_t OF_finddevice(const char *path);
ssize_t OF_getprop(phandle_t node, const char *name, void *buf, size_t len);
int OF_decode_addr(phandle_t dev, int regno, bus_space_tag_t *tag,
    bus_space_handle_t *handle, bus_size_t *size);
phandle_t ofw_bus_find_compatible(phandle_t node, const char *compat);
int ofw_bus_node_status_okay(phandle_t node);

#endif /* AUXSHIM_H */
