/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 The freebsd-rpi-bt authors
 *
 * Host test of driver/rpibtuart.c against the kernel shim in uartkern/:
 * device lookup and its refusals, the register snapshot under the lock,
 * the firmware queries and the power-on write, the module event handler.
 */

#include <stdio.h>
#include <string.h>

/* testlib.h first: the shim turns malloc() and free() into macros. */
#include "../testlib.h"
#include "uartkern/uartshim.h"

/* What rpibtuart.c leaves behind through the shim's declaration macros. */
extern int *shimInt_unit;
extern shimSysctlProc *shimProc_regs, *shimProc_fw, *shimProc_poweron;
extern moduledata_t *shimModule;

/* ---- the stand-ins ------------------------------------------------------ */
struct malloc_type M_TEMP[1];
int kdb_active;

static struct {
	int noDevclass, noDevice, detached;
	int topoDepth, topoCalls, spinDepth, spinCalls, mallocs, frees;
	uint32_t regs[0x48 / 4];
	int readDr;			/* reads of offset 0 (DR): must stay 0 */
	int propErr[4];			/* error per property call, in order */
	uint32_t propState[4];
	int propCalls;
	uint32_t propTags[4], propIds[4];
	int rateErr, powerErr, powerCalls;
	uint32_t powerId;
	boolean_t powerOn;
} sh;

static struct uart_class pl011Class = { "pl011" };
static struct uart_class otherClass = { "ns8250" };
static struct mtx hwmtx;
static struct uart_softc softc;
static int devclassDummy, deviceDummy;

void *
shimMalloc(size_t size, struct malloc_type *type, int flags)
{
	CHECK(type == M_TEMP);
	CHECK(flags == M_WAITOK);
	sh.mallocs++;
	return ((malloc)(size));
}

void
shimFree(void *p, struct malloc_type *type)
{
	CHECK(type == M_TEMP);
	sh.frees++;
	(free)(p);
}

void
mtx_lock_spin(struct mtx *m)
{
	CHECK(m == &hwmtx);
	CHECK(sh.topoDepth == 1);
	sh.spinDepth++;
	sh.spinCalls++;
}

void
mtx_unlock_spin(struct mtx *m)
{
	CHECK(m == &hwmtx);
	sh.spinDepth--;
}

devclass_t
devclass_find(const char *name)
{
	CHECK(strcmp(name, "uart") == 0);
	CHECK(sh.topoDepth == 1);
	return (sh.noDevclass ? NULL : (devclass_t)&devclassDummy);
}

device_t
devclass_get_device(devclass_t dc, int unit)
{
	CHECK(dc == (devclass_t)&devclassDummy);
	return (sh.noDevice || unit != 0 ? NULL : (device_t)&deviceDummy);
}

void *
device_get_softc(device_t dev)
{
	CHECK(dev == (device_t)&deviceDummy);
	return (&softc);
}

int
device_is_attached(device_t dev)
{
	CHECK(dev == (device_t)&deviceDummy);
	return (!sh.detached);
}

void
bus_topo_lock(void)
{
	sh.topoDepth++;
	sh.topoCalls++;
}

void
bus_topo_unlock(void)
{
	sh.topoDepth--;
}

uint32_t
bus_space_read_4(bus_space_tag_t t, bus_space_handle_t h, bus_size_t off)
{
	CHECK(t == 7 && h == 9);
	CHECK(sh.spinDepth == (kdb_active ? 0 : 1));
	CHECK(off % 4 == 0 && off < sizeof(sh.regs));
	if (off == 0)
		sh.readDr++;
	return (off < sizeof(sh.regs) ? sh.regs[off / 4] : 0);
}

int
bcm2835_mbox_property(void *msg, size_t size)
{
	uint32_t *w = msg;
	int i;

	/* hdr (2 words), tag hdr (3), id, state, end tag. */
	CHECK(size == 8 * sizeof(uint32_t));
	CHECK(w[0] == size && w[1] == BCM2835_MBOX_CODE_REQ);
	CHECK(w[3] == 8 && w[4] == 4 && w[7] == 0);
	i = sh.propCalls++;
	if (i >= 4)
		return (EIO);
	sh.propTags[i] = w[2];
	sh.propIds[i] = w[5];
	w[6] = sh.propState[i];
	return (sh.propErr[i]);
}

int
bcm2835_mbox_get_clock_rate(uint32_t id, uint32_t *hz)
{
	CHECK(id == 2);
	*hz = 48000000;
	return (sh.rateErr);
}

int
bcm2835_mbox_set_power_state(uint32_t id, boolean_t on)
{
	sh.powerCalls++;
	sh.powerId = id;
	sh.powerOn = on;
	return (sh.powerErr);
}

int
sysctl_handle_string(struct sysctl_oid *oidp, char *s, intmax_t len,
    struct sysctl_req *req)
{
	(void)oidp;
	CHECK(len == 512);
	CHECK(req->newptr == NULL);
	snprintf(req->out, sizeof(req->out), "%s", s);
	return (req->err);
}

int
sysctl_handle_int(struct sysctl_oid *oidp, int *v, intmax_t arg,
    struct sysctl_req *req)
{
	(void)oidp;
	CHECK(arg == 0);
	req->outInt = *v;
	if (req->err == 0 && req->newptr != NULL)
		*v = req->newval;
	return (req->err);
}

/* ---- tests -------------------------------------------------------------- */

/* A pl011 at unit 0 as FreeBSD leaves it after an open, rclk 48 MHz. */
static void
reset(void)
{
	memset(&sh, 0, sizeof(sh));
	memset(&softc, 0, sizeof(softc));
	softc.sc_class = &pl011Class;
	softc.sc_bas.bst = 7;
	softc.sc_bas.bsh = 9;
	softc.sc_bas.rclk = 48000000;
	softc.sc_bas.regshft = 2;
	softc.sc_bas.regiowidth = 4;
	softc.sc_hwmtx = &hwmtx;
	sh.regs[0x30 / 4] = 0x301;
	sh.regs[0x2c / 4] = 0x70;
	sh.regs[0x24 / 4] = 26;
	sh.regs[0x28 / 4] = 2;
	sh.regs[0x18 / 4] = 0x90;
	sh.regs[0x34 / 4] = 0x19;
	sh.regs[0x38 / 4] = 0x70;
	sh.regs[0x3c / 4] = 0x20;
	sh.regs[0] = 0x41;
	*shimInt_unit = 0;
	kdb_active = 0;
}

/* Every lock taken was released, every buffer freed. */
static void
balanced(void)
{
	CHECK_EQ(sh.topoDepth, 0);
	CHECK_EQ(sh.spinDepth, 0);
	CHECK_EQ(sh.mallocs, sh.frees);
	CHECK_EQ(sh.readDr, 0);
}

static int
readRegs(struct sysctl_req *req)
{
	memset(req, 0, sizeof(*req));
	return (shimProc_regs(NULL, NULL, 0, req));
}

static void
testRegs(void)
{
	struct sysctl_req req;

	reset();
	CHECK_EQ(readRegs(&req), 0);
	CHECK_STR(req.out,
	    "cr=0x0301 uarten=1 txe=1 rxe=1 lbe=0 rts=0 rtsen=0 ctsen=0\n"
	    "lcrh=0x70 wlen=8 fen=1 stp2=0 pen=0 brk=0\n"
	    "ibrd=26 fbrd=2 rclk=48000000 baud=115246\n"
	    "fr=0x90 cts=0 busy=0 rxfe=1 txff=0 rxff=0 txfe=1\n"
	    "ifls=0x19 imsc=0x070 ris=0x020\n"
	    "findings=rtsoff\n");
	CHECK_EQ(sh.topoCalls, 1);
	CHECK_EQ(sh.spinCalls, 1);
	CHECK_EQ(sh.mallocs, 1);
	balanced();

	/* The reader's error comes back, the buffer is still freed. */
	reset();
	memset(&req, 0, sizeof(req));
	req.err = ENOMEM;
	CHECK_EQ(shimProc_regs(NULL, NULL, 0, &req), ENOMEM);
	balanced();

	/* Under the debugger the spin lock is not taken (uart_lock()). */
	reset();
	kdb_active = 1;
	CHECK_EQ(readRegs(&req), 0);
	CHECK_EQ(sh.spinCalls, 0);
	kdb_active = 0;
}

static void
testRefusals(void)
{
	struct sysctl_req req;

	reset();
	sh.noDevclass = 1;
	CHECK_EQ(readRegs(&req), ENXIO);
	balanced();
	reset();
	sh.noDevice = 1;
	CHECK_EQ(readRegs(&req), ENXIO);
	reset();
	*shimInt_unit = 3;
	CHECK_EQ(readRegs(&req), ENXIO);
	reset();
	sh.detached = 1;
	CHECK_EQ(readRegs(&req), ENXIO);
	balanced();

	reset();
	softc.sc_class = NULL;
	CHECK_EQ(readRegs(&req), ENODEV);
	reset();
	softc.sc_class = &otherClass;
	CHECK_EQ(readRegs(&req), ENODEV);
	reset();
	softc.sc_bas.regiowidth = 1;
	CHECK_EQ(readRegs(&req), ENODEV);
	reset();
	softc.sc_bas.regshft = 0;
	CHECK_EQ(readRegs(&req), ENODEV);
	/* Nothing read, nothing locked, nothing allocated. */
	CHECK_EQ(sh.spinCalls, 0);
	CHECK_EQ(sh.mallocs, 0);
	balanced();
}

static void
testFw(void)
{
	struct sysctl_req req;

	reset();
	sh.propState[0] = 1;
	sh.propState[1] = 1;
	memset(&req, 0, sizeof(req));
	CHECK_EQ(shimProc_fw(NULL, NULL, 0, &req), 0);
	CHECK_STR(req.out, "fw.power=0x1 on=1 missing=0\n"
	    "fw.clock=0x1 on=1 missing=0\nfw.rate=48000000\n");
	CHECK_EQ(sh.propCalls, 2);
	CHECK_EQ(sh.propTags[0], 0x00020001);
	CHECK_EQ(sh.propIds[0], 1);
	CHECK_EQ(sh.propTags[1], 0x00030001);
	CHECK_EQ(sh.propIds[1], 2);
	balanced();

	reset();
	sh.propErr[0] = EIO;
	sh.propErr[1] = ENXIO;
	sh.rateErr = ENXIO;
	memset(&req, 0, sizeof(req));
	CHECK_EQ(shimProc_fw(NULL, NULL, 0, &req), 0);
	CHECK_STR(req.out, "fw.power=error 5\nfw.clock=error 6\n"
	    "fw.rate=error 6\n");
	balanced();
}

static void
testPowerOn(void)
{
	struct sysctl_req req;
	int dummy = 1;

	/* A read shows 0 and changes nothing. */
	reset();
	memset(&req, 0, sizeof(req));
	CHECK_EQ(shimProc_poweron(NULL, NULL, 0, &req), 0);
	CHECK_EQ(req.outInt, 0);
	CHECK_EQ(sh.powerCalls, 0);

	/* A failed copy-in is returned. */
	req.newptr = &dummy;
	req.newval = 1;
	req.err = EFAULT;
	CHECK_EQ(shimProc_poweron(NULL, NULL, 0, &req), EFAULT);
	CHECK_EQ(sh.powerCalls, 0);

	/* Only 1 is accepted. */
	req.err = 0;
	req.newval = 2;
	CHECK_EQ(shimProc_poweron(NULL, NULL, 0, &req), EINVAL);
	req.newval = 0;
	CHECK_EQ(shimProc_poweron(NULL, NULL, 0, &req), EINVAL);
	CHECK_EQ(sh.powerCalls, 0);

	req.newval = 1;
	CHECK_EQ(shimProc_poweron(NULL, NULL, 0, &req), 0);
	CHECK_EQ(sh.powerCalls, 1);
	CHECK_EQ(sh.powerId, 1);
	CHECK_EQ(sh.powerOn, TRUE);
	sh.powerErr = EIO;
	CHECK_EQ(shimProc_poweron(NULL, NULL, 0, &req), EIO);
	CHECK_EQ(sh.powerCalls, 2);
}

static void
testModule(void)
{
	CHECK_STR(shimModule->name, "rpibtuart");
	CHECK_EQ(shimModule->evhand(NULL, MOD_LOAD, NULL), 0);
	CHECK_EQ(shimModule->evhand(NULL, MOD_UNLOAD, NULL), 0);
	CHECK_EQ(shimModule->evhand(NULL, MOD_SHUTDOWN, NULL), EOPNOTSUPP);
}

int
main(void)
{
	testRegs();
	testRefusals();
	testFw();
	testPowerOn();
	testModule();
	return (testDone("rpibtuart"));
}
