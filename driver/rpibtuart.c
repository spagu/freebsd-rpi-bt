/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 The freebsd-rpi-bt authors
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE AUTHORS AND CONTRIBUTORS ``AS IS'' AND
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED.  IN NO EVENT SHALL THE AUTHORS OR CONTRIBUTORS BE LIABLE
 * FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
 * OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
 * HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
 * LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
 * OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
 * SUCH DAMAGE.
 */

/*
 * rpibtuart: diagnostic module for the PL011 that carries the radio.
 *
 * uart(4) owns the register window, and /dev/mem on arm64 reads device
 * registers as normal memory (sys/arm64/arm64/mem.c), so a trustworthy
 * read of the PL011 has to come from the kernel.  This module reads the
 * registers of an attached pl011 uart(4) device through its own bus space
 * handle, under its hardware lock, and asks the firmware for the power
 * state and clock of UART0.  It changes nothing, except on an explicit
 * write of 1 to hw.rpibtuart.poweron.
 *
 *   hw.rpibtuart.unit      uart(4) unit to look at (default 0)
 *   hw.rpibtuart.regs      register snapshot, decoded (pl011regs.c)
 *   hw.rpibtuart.fw        firmware power state, clock state, clock rate
 *   hw.rpibtuart.poweron   write 1: ask the firmware to power UART0 on
 *
 * No register with a side effect on read (DR) is touched.
 */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/bus.h>
#include <sys/kernel.h>
#include <sys/lock.h>
#include <sys/malloc.h>
#include <sys/module.h>
#include <sys/mutex.h>
#include <sys/sysctl.h>

#include <machine/bus.h>

#include <dev/uart/uart.h>
#include <dev/uart/uart_cpu.h>
#include <dev/uart/uart_bus.h>

#include <arm/broadcom/bcm2835/bcm2835_mbox_prop.h>

#include "pl011regs.h"

/* Firmware mailbox property interface: clock id and clock state tag. */
#define RPIBTUART_CLOCK_UART	2
#define RPIBTUART_TAG_GET_CLOCK_STATE 0x00030001

/*
 * Text buffer of the string sysctls.  The longest text pl011Format() or
 * pl011FormatFw() can produce (every field at its widest, every finding
 * named) is under 400 bytes, so the formatters never truncate here.
 */
#define RPIBTUART_TEXT	512

struct rpibtUartMsgState {
	struct bcm2835_mbox_hdr hdr;
	struct bcm2835_mbox_tag_hdr tagHdr;
	uint32_t id;
	uint32_t state;
	uint32_t endTag;
};

static int rpibtUartUnit;

static SYSCTL_NODE(_hw, OID_AUTO, rpibtuart, CTLFLAG_RW | CTLFLAG_MPSAFE, 0,
    "PL011 diagnostics for the Bluetooth radio's UART");
SYSCTL_INT(_hw_rpibtuart, OID_AUTO, unit, CTLFLAG_RW, &rpibtUartUnit, 0,
    "uart(4) unit to look at");

static uint32_t
rpibtUartRead(struct uart_bas *bas, bus_size_t off)
{
	return (bus_space_read_4(bas->bst, bas->bsh, off));
}

/*
 * Snapshot of the registers of uart unit, which must be an attached pl011.
 * The topology lock keeps the device from going away; the hardware spin
 * lock keeps the snapshot consistent with the driver's own accesses.
 */
static int
rpibtUartSnapshot(int unit, struct pl011Regs *r)
{
	struct uart_softc *sc;
	struct uart_bas *bas;
	devclass_t dc;
	device_t dev;
	int error;

	error = 0;
	bus_topo_lock();
	dc = devclass_find("uart");
	dev = dc != NULL ? devclass_get_device(dc, unit) : NULL;
	if (dev == NULL || !device_is_attached(dev)) {
		error = ENXIO;
		goto out;
	}
	sc = device_get_softc(dev);
	if (sc->sc_class == NULL || strcmp(sc->sc_class->name, "pl011") != 0 ||
	    sc->sc_bas.regiowidth != 4) {
		error = ENODEV;
		goto out;
	}
	bas = &sc->sc_bas;
	/* The driver's offsets are register index << regshft (2 here). */
	if (bas->regshft != 2) {
		error = ENODEV;
		goto out;
	}
	uart_lock(sc->sc_hwmtx);
	r->cr = rpibtUartRead(bas, PL011_CR);
	r->lcrh = rpibtUartRead(bas, PL011_LCRH);
	r->ibrd = rpibtUartRead(bas, PL011_IBRD);
	r->fbrd = rpibtUartRead(bas, PL011_FBRD);
	r->fr = rpibtUartRead(bas, PL011_FR);
	r->ifls = rpibtUartRead(bas, PL011_IFLS);
	r->imsc = rpibtUartRead(bas, PL011_IMSC);
	r->ris = rpibtUartRead(bas, PL011_RIS);
	r->rclk = bas->rclk;
	uart_unlock(sc->sc_hwmtx);
out:
	bus_topo_unlock();
	return (error);
}

/* Hand text (from malloc) to the reader of a string sysctl, then free it. */
static int
rpibtUartReply(struct sysctl_oid *oidp, struct sysctl_req *req, char *text)
{
	int error;

	error = sysctl_handle_string(oidp, text, RPIBTUART_TEXT, req);
	free(text, M_TEMP);
	return (error);
}

static int
rpibtUartSysctlRegs(SYSCTL_HANDLER_ARGS)
{
	struct pl011Regs r;
	char *text;
	int error;

	memset(&r, 0, sizeof(r));
	error = rpibtUartSnapshot(rpibtUartUnit, &r);
	if (error != 0)
		return (error);
	text = malloc(RPIBTUART_TEXT, M_TEMP, M_WAITOK);
	(void)pl011Format(&r, text, RPIBTUART_TEXT);
	return (rpibtUartReply(oidp, req, text));
}
SYSCTL_PROC(_hw_rpibtuart, OID_AUTO, regs,
    CTLTYPE_STRING | CTLFLAG_RD | CTLFLAG_MPSAFE, NULL, 0,
    rpibtUartSysctlRegs, "A", "PL011 register snapshot, decoded");

/* One "get" property tag with a 32-bit id in and id plus state out. */
static int
rpibtUartGetState(uint32_t tag, uint32_t id, uint32_t *state)
{
	struct rpibtUartMsgState msg;
	int error;

	memset(&msg, 0, sizeof(msg));
	msg.hdr.buf_size = sizeof(msg);
	msg.hdr.code = BCM2835_MBOX_CODE_REQ;
	msg.tagHdr.tag = tag;
	msg.tagHdr.val_buf_size = 2 * sizeof(uint32_t);
	msg.tagHdr.val_len = sizeof(uint32_t);
	msg.id = id;
	error = bcm2835_mbox_property(&msg, sizeof(msg));
	*state = msg.state;
	return (error);
}

static int
rpibtUartSysctlFw(SYSCTL_HANDLER_ARGS)
{
	struct pl011Fw fw;
	char *text;

	memset(&fw, 0, sizeof(fw));
	fw.powerErr = rpibtUartGetState(BCM2835_MBOX_TAG_GET_POWER_STATE,
	    BCM2835_MBOX_POWER_ID_UART0, &fw.power);
	fw.clockErr = rpibtUartGetState(RPIBTUART_TAG_GET_CLOCK_STATE,
	    RPIBTUART_CLOCK_UART, &fw.clockState);
	fw.rateErr = bcm2835_mbox_get_clock_rate(RPIBTUART_CLOCK_UART,
	    &fw.rate);
	text = malloc(RPIBTUART_TEXT, M_TEMP, M_WAITOK);
	(void)pl011FormatFw(&fw, text, RPIBTUART_TEXT);
	return (rpibtUartReply(oidp, req, text));
}
SYSCTL_PROC(_hw_rpibtuart, OID_AUTO, fw,
    CTLTYPE_STRING | CTLFLAG_RD | CTLFLAG_MPSAFE, NULL, 0,
    rpibtUartSysctlFw, "A", "Firmware power state and clock of UART0");

static int
rpibtUartSysctlPowerOn(SYSCTL_HANDLER_ARGS)
{
	int error, val;

	val = 0;
	error = sysctl_handle_int(oidp, &val, 0, req);
	if (error != 0 || req->newptr == NULL)
		return (error);
	if (val != 1)
		return (EINVAL);
	return (bcm2835_mbox_set_power_state(BCM2835_MBOX_POWER_ID_UART0,
	    TRUE));
}
SYSCTL_PROC(_hw_rpibtuart, OID_AUTO, poweron,
    CTLTYPE_INT | CTLFLAG_RW | CTLFLAG_MPSAFE, NULL, 0,
    rpibtUartSysctlPowerOn, "I",
    "Write 1 to ask the firmware to power UART0 on (reads 0)");

static int
rpibtUartModevent(module_t mod __unused, int type, void *data __unused)
{
	switch (type) {
	case MOD_LOAD:
	case MOD_UNLOAD:
		return (0);
	default:
		return (EOPNOTSUPP);
	}
}

static moduledata_t rpibtUartMod = {
	"rpibtuart",
	rpibtUartModevent,
	NULL
};
DECLARE_MODULE(rpibtuart, rpibtUartMod, SI_SUB_DRIVERS, SI_ORDER_ANY);
MODULE_VERSION(rpibtuart, 1);
