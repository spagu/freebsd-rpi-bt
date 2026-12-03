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
 * rpi5bt, UART part: uart(4) on the Pi 5's "uarta" block, a child of
 * nexus0 with the DTB's register window and GSI 308 (docs/pi5.md).
 *
 * The driver is named uart_driver_name, so the device joins devclass
 * uart and gets the next unit and the ttyuN/cuauN nodes; probe, attach
 * and detach are uart(4)'s own, with uart_ns8250_class, register shift
 * 2, width 4 and a 96 MHz clock (or its auto flow control copy with
 * hw.rpi5bt.afe=1, rpi5bt_afe.c).  Before uart_bus_probe() the MCR bits
 * that make ns8250_probe() answer ENXIO (7 and 5) are cleared, with
 * one store and only when one of them is set.
 *
 * Unload: the module handler runs after uart(4) has detached the
 * device (or never attached it), deletes the child and unmaps the
 * interrupt; it does that after a failed probe or attach too.
 */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/bus.h>
#include <sys/conf.h>
#include <sys/kernel.h>
#include <sys/module.h>
#include <sys/rman.h>

#include <machine/bus.h>
#include <machine/resource.h>

#include <contrib/dev/acpica/include/acpi.h>
#include <dev/acpica/acpivar.h>

#include <dev/uart/uart.h>
#include <dev/uart/uart_bus.h>

#include "rpi5btrule.h"
#include "rpi5bt_var.h"

static device_t	rpi5btUartChild;	/* of nexus0, ours */
static u_int	rpi5btUartIrq;		/* INTRNG number of GSI 308 */
static bool	rpi5btUartIrqMapped;

static void
rpi5btUartSetState(enum rpi5btState state, enum rpi5btGuard guard,
    uint32_t mcr, uint32_t lcr, uint32_t ier)
{

	rpi5btUartText(rpi5btUartState, sizeof(rpi5btUartState), state, guard,
	    mcr, lcr, ier);
}

static void
rpi5btUartNotUsed(enum rpi5btGuard guard)
{

	if (guard != RPI5BT_GUARD_OK)
		printf("rpi5bt: uart: not used: %s\n", rpi5btGuardText(guard));
	rpi5btUartSetState(RPI5BT_STATE_NOT_USED, guard, 0, 0, 0);
}

/* Undo identify: the child, then the interrupt mapping. */
static void
rpi5btUartRemove(void)
{

	rpi5btDeleteChild(rpi5btUartChild);
	rpi5btUartChild = NULL;
	if (rpi5btUartIrqMapped)
		intr_unmap_irq(rpi5btUartIrq);
	rpi5btUartIrqMapped = false;
}

/* Mode 1: MCR, LCR and IER once; no read of RBR, IIR or LSR. */
static void
rpi5btUartCheck(device_t child)
{
	uint32_t offs[3], w[3];

	offs[0] = rpi5btUartRegOffset(RPI5BT_REG_MCR);
	offs[1] = rpi5btUartRegOffset(RPI5BT_REG_LCR);
	offs[2] = rpi5btUartRegOffset(RPI5BT_REG_IER);
	if (rpi5btReadWords(child, rpi5btAcpiAddr(RPI5BT_UART_DTB),
	    RPI5BT_UART_SIZE, offs, w, 3) != 0) {
		rpi5btUartNotUsed(RPI5BT_GUARD_RESERVE);
		return;
	}
	printf("rpi5bt: uart: mcr 0x%02x lcr 0x%02x ier 0x%02x%s; "
	    "nothing written\n", w[0], w[1], w[2],
	    rpi5btMcrSanitise(w[0]) != w[0] ? " (MCR would be cleared)" : "");
	rpi5btUartSetState(RPI5BT_STATE_CHECKED, RPI5BT_GUARD_OK, w[0], w[1],
	    w[2]);
}

/* Mode 2: the child keeps the window and the interrupt for uart(4). */
static enum rpi5btGuard
rpi5btUartAddResources(device_t child)
{
	int irq;

	if (bus_set_resource(child, SYS_RES_MEMORY, 0,
	    rpi5btAcpiAddr(RPI5BT_UART_DTB), RPI5BT_UART_SIZE) != 0)
		return (RPI5BT_GUARD_RESERVE);
	irq = acpi_map_intr(child, rpi5btGsi(RPI5BT_UART_SPI), NULL);
	if (irq < 0)
		return (RPI5BT_GUARD_INTR);
	rpi5btUartIrq = (u_int)irq;
	rpi5btUartIrqMapped = true;
	if (bus_set_resource(child, SYS_RES_IRQ, 0, irq, 1) != 0)
		return (RPI5BT_GUARD_INTR);
	return (RPI5BT_GUARD_OK);
}

static void
rpi5btUartIdentify(driver_t *driver, device_t parent)
{
	enum rpi5btMode mode;
	enum rpi5btGuard guard;

	if (rpi5btUartChild != NULL || device_get_unit(parent) != 0)
		return;
	mode = rpi5btModeGet("uart", &rpi5btUartMode);
	if (mode == RPI5BT_MODE_OFF)
		return;
	guard = rpi5btGuardsHold("uart", false);
	if (guard != RPI5BT_GUARD_OK) {
		rpi5btUartSetState(RPI5BT_STATE_NOT_USED, guard, 0, 0, 0);
		return;
	}
	rpi5btUartChild = rpi5btAddChild(parent, uart_driver_name);
	if (rpi5btUartChild == NULL) {
		rpi5btUartNotUsed(RPI5BT_GUARD_CHILD);
		return;
	}
	if (mode == RPI5BT_MODE_CHECK) {
		rpi5btUartCheck(rpi5btUartChild);
		rpi5btUartRemove();
		return;
	}
	guard = rpi5btUartAddResources(rpi5btUartChild);
	if (guard != RPI5BT_GUARD_OK) {
		rpi5btUartRemove();
		rpi5btUartNotUsed(guard);
	}
}

/* Clear MCR bits 7 and 5 if set: one store, one read-back, logged. */
static int
rpi5btUartSanitise(device_t dev)
{
	struct resource *res;
	uint32_t mcr, now, reg;
	int rid = 0;

	res = bus_alloc_resource_any(dev, SYS_RES_MEMORY, &rid, RF_ACTIVE);
	if (res == NULL)
		return (ENXIO);
	reg = rpi5btUartRegOffset(RPI5BT_REG_MCR);
	mcr = bus_read_4(res, reg);
	if (rpi5btMcrSanitise(mcr) != mcr) {
		bus_write_4(res, reg, rpi5btMcrSanitise(mcr));
		now = bus_read_4(res, reg);
		device_printf(dev, "MCR 0x%02x cleared to 0x%02x\n", mcr, now);
	}
	(void)bus_release_resource(dev, SYS_RES_MEMORY, rid, res);
	return (0);
}

static int
rpi5btUartProbe(device_t dev)
{
	struct uart_softc *sc;
	int error;

	if (dev != rpi5btUartChild)
		return (ENXIO);
	error = rpi5btUartSanitise(dev);
	if (error != 0)
		return (error);
	sc = device_get_softc(dev);
	sc->sc_class = rpi5btAfeClassGet();
	device_set_desc(dev, "Raspberry Pi 5 Bluetooth UART");
	return (uart_bus_probe(dev, RPI5BT_UART_REGSHIFT, RPI5BT_UART_IOWIDTH,
	    RPI5BT_UART_RCLK, 0, 0, 0));
}

static int
rpi5btUartAttach(device_t dev)
{
	int error;

	error = uart_bus_attach(dev);
	if (error == 0)
		rpi5btUartSetState(RPI5BT_STATE_ATTACHED, RPI5BT_GUARD_OK, 0,
		    0, 0);
	return (error);
}

static int
rpi5btUartEvent(module_t mod, int what, void *arg)
{

	if (what == MOD_UNLOAD) {
		rpi5btUartRemove();
		rpi5btAfeUnload();
	}
	return (0);
}

static device_method_t rpi5btUartMethods[] = {
	DEVMETHOD(device_identify,	rpi5btUartIdentify),
	DEVMETHOD(device_probe,		rpi5btUartProbe),
	DEVMETHOD(device_attach,	rpi5btUartAttach),
	DEVMETHOD(device_detach,	uart_bus_detach),
	DEVMETHOD(device_resume,	uart_bus_resume),
	DEVMETHOD_END
};

static driver_t rpi5btUartDriver = {
	uart_driver_name,
	rpi5btUartMethods,
	sizeof(struct uart_softc),
};

DRIVER_MODULE(rpi5bt_uart, nexus, rpi5btUartDriver, rpi5btUartEvent, NULL);
