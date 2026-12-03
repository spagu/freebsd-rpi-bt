/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 The freebsd-rpi-bt authors
 *
 * Kernel shim for the host test of driver/rpibtuart.c.  THIS SHIM PROVES
 * LOGIC, NOT KERNEL CORRECTNESS: it models only the few kernel interfaces
 * the module touches (newbus lookup, uart(4) softc fields, bus space read,
 * spin lock, sysctl handlers, firmware mailbox), as simply as possible.
 * Field names follow FreeBSD 15.1; layouts do not.
 *
 * Every header of this directory includes this file.  The test side is in
 * uartshimapi.h and ../uart_test.c.
 */

#ifndef UARTSHIM_H
#define UARTSHIM_H

#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifndef __unused
#define __unused	__attribute__((unused))
#endif

typedef unsigned int u_int;
typedef int boolean_t;
#define TRUE	1
#define FALSE	0

/* ---- malloc, spin mutex, kdb ------------------------------------------- */
struct malloc_type { int dummy; };
extern struct malloc_type M_TEMP[1];
#define M_WAITOK	0x0002
void *shimMalloc(size_t size, struct malloc_type *type, int flags);
void shimFree(void *p, struct malloc_type *type);
#define malloc(size, type, flags)	shimMalloc((size), (type), (flags))
#define free(p, type)			shimFree((p), (type))

struct mtx { int locked; };
void mtx_lock_spin(struct mtx *m);
void mtx_unlock_spin(struct mtx *m);
extern int kdb_active;

/* ---- newbus, bus space -------------------------------------------------- */
typedef struct shimDevclass *devclass_t;
typedef struct shimDevice *device_t;
devclass_t devclass_find(const char *name);
device_t devclass_get_device(devclass_t dc, int unit);
void *device_get_softc(device_t dev);
int device_is_attached(device_t dev);
void bus_topo_lock(void);
void bus_topo_unlock(void);

typedef uintptr_t bus_space_tag_t;
typedef uintptr_t bus_space_handle_t;
typedef size_t bus_size_t;
uint32_t bus_space_read_4(bus_space_tag_t t, bus_space_handle_t h,
    bus_size_t off);

/* ---- uart(4) ------------------------------------------------------------ */
struct uart_bas {
	bus_space_tag_t bst;
	bus_space_handle_t bsh;
	u_int rclk, regshft, regiowidth;
};
struct uart_class { const char *name; };
struct uart_softc {
	struct uart_class *sc_class;
	struct uart_bas sc_bas;
	struct mtx *sc_hwmtx;
};

static inline void
uart_lock(struct mtx *hwmtx)
{
	if (!kdb_active && hwmtx != NULL)
		mtx_lock_spin(hwmtx);
}

static inline void
uart_unlock(struct mtx *hwmtx)
{
	if (!kdb_active && hwmtx != NULL)
		mtx_unlock_spin(hwmtx);
}

/* ---- firmware mailbox --------------------------------------------------- */
#define BCM2835_MBOX_CODE_REQ			0
#define BCM2835_MBOX_POWER_ID_UART0		0x00000001
#define BCM2835_MBOX_TAG_GET_POWER_STATE	0x00020001
struct bcm2835_mbox_hdr { uint32_t buf_size, code; };
struct bcm2835_mbox_tag_hdr { uint32_t tag, val_buf_size, val_len; };
int bcm2835_mbox_property(void *msg, size_t size);
int bcm2835_mbox_get_clock_rate(uint32_t id, uint32_t *hz);
int bcm2835_mbox_set_power_state(uint32_t id, boolean_t on);

/* ---- sysctl: each declaration leaves a pointer the test can use ---------- */
struct sysctl_oid { int dummy; };
struct sysctl_req {
	void *newptr;		/* non-NULL: a write of newval */
	int newval;
	int err;		/* what the sysctl_handle_* stand-ins return */
	char out[1024];		/* what a read returned */
	int outInt;
};
#define SYSCTL_HANDLER_ARGS	struct sysctl_oid *oidp, void *arg1,	\
	intmax_t arg2, struct sysctl_req *req
typedef int shimSysctlProc(SYSCTL_HANDLER_ARGS);
int sysctl_handle_string(struct sysctl_oid *oidp, char *s, intmax_t len,
    struct sysctl_req *req);
int sysctl_handle_int(struct sysctl_oid *oidp, int *v, intmax_t arg,
    struct sysctl_req *req);
#define SYSCTL_NODE(parent, nbr, name, access, handler, descr)		\
	struct sysctl_oid shimNode_##name __attribute__((unused))
#define SYSCTL_INT(parent, nbr, name, access, ptr, val, descr)		\
	int *shimInt_##name = (ptr)
#define SYSCTL_PROC(parent, nbr, name, access, ptr, arg, handler, fmt,	\
    descr)								\
	shimSysctlProc *shimProc_##name = (handler)

/* ---- module ------------------------------------------------------------- */
typedef void *module_t;
#define MOD_LOAD	0
#define MOD_UNLOAD	1
#define MOD_SHUTDOWN	2
typedef struct {
	const char *name;
	int (*evhand)(module_t mod, int type, void *data);
	void *priv;
} moduledata_t;
#define DECLARE_MODULE(name, data, sub, order)				\
	moduledata_t *shimModule = &(data)
#define MODULE_VERSION(name, version)

#endif /* UARTSHIM_H */
