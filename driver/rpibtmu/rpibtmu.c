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
 * rpibtmu: the kernel's mini UART driver with patches/uart_dev_mu.diff,
 * as a module, to test that patch on a stock GENERIC kernel.
 *
 * uart(4) and uart_mu are compiled into GENERIC, so the stock uart.ko
 * cannot be loaded next to them.  The Makefile copies
 * SYSDIR/dev/uart/uart_dev_mu.c, applies the patch, and this file
 * includes the result: every symbol of it is static, so nothing clashes
 * with the kernel's copy.  The driver below is that file's uart_mu_class
 * behind its own name.
 *
 * The probe returns BUS_PROBE_NOWILDCARD: the driver never takes a device
 * by itself, only one handed to it with
 * "devctl set driver -f uart1 rpibtmu".  The built-in driver would win a
 * normal probe, since both return 0 and the built-in one comes first in
 * the driver list (kern/subr_bus.c:747, :1738).  The way back is
 * "devctl set driver -f rpibtmu1 uart".
 *
 * Attach moves the device to unit RPIBTMU_UNIT before uart_bus_attach():
 * the tty is named after the unit ("u%r", uart_tty.c:438), so unit 0 of
 * this devclass would ask for ttyu0, the console's name.  With unit 1 the
 * device is /dev/cuau1, as the built-in uart1 was.
 *
 * Test only: hw.rpibtmu.flow holds bits 2-7 of AUX_MU_CNTL_REG (receive
 * auto flow on RTS, transmit auto flow on CTS, RTS level, RTS and CTS
 * assert levels; BCM2835 ARM Peripherals 2.2.2).  The Makefile ORs it
 * into the two writes that turn the UART back on (uart_mu_param() and
 * uart_mu_bus_ungrab()), so a value takes effect at the next open or
 * speed change.  0, the default, leaves the driver as the patch has it.
 * Pins 30 and 31 must be muxed to alt5 by hand for the bits to reach
 * the radio.
 *
 * Test only: hw.rpibtmu.txdone set to 1 undoes part 3 of the patch in
 * uart_mu_bus_ipend(): the transmitter is reported idle on
 * AUX_MU_STAT_REG bit 9 (FIFO empty and the last bit out, the moment the
 * unpatched driver waits for with LSR_TXIDLE) instead of bit 8 (FIFO
 * empty).  It is read at every interrupt, so it takes effect at once.
 */

#include <sys/param.h>
#include <sys/kernel.h>
#include <sys/sysctl.h>

#define	RPIBTMU_FLOW_MASK	0xfcU

static u_int rpibtmuFlow;
static int rpibtmuTxDone;

/* STAT bit uart_mu_bus_ipend() waits for; STAT_* come from the file below. */
#define	rpibtmuTxIdle	(rpibtmuTxDone ? STAT_TX_DONE : STAT_TX_EMPTY)

#include "uart_dev_mu_patched.c"

#include <sys/module.h>

static int
rpibtmuFlowSysctl(SYSCTL_HANDLER_ARGS)
{
	u_int val;
	int err;

	val = rpibtmuFlow;
	err = sysctl_handle_int(oidp, &val, 0, req);
	if (err != 0 || req->newptr == NULL)
		return (err);
	if ((val & ~RPIBTMU_FLOW_MASK) != 0)
		return (EINVAL);
	rpibtmuFlow = val;
	return (0);
}

static SYSCTL_NODE(_hw, OID_AUTO, rpibtmu, CTLFLAG_RW | CTLFLAG_MPSAFE, 0,
    "rpibtmu test driver");
SYSCTL_PROC(_hw_rpibtmu, OID_AUTO, flow,
    CTLTYPE_UINT | CTLFLAG_RW | CTLFLAG_MPSAFE, NULL, 0, rpibtmuFlowSysctl,
    "IU", "AUX_MU_CNTL bits 2-7 ORed in at the next open (test only)");
SYSCTL_INT(_hw_rpibtmu, OID_AUTO, txdone, CTLFLAG_RW, &rpibtmuTxDone, 0,
    "Transmitter idle on STAT bit 9 instead of bit 8, as unpatched "
    "(test only)");

#include <dev/ofw/ofw_bus_subr.h>

#define	RPIBTMU_UNIT	1

static int
rpibtmuProbe(device_t dev)
{
	struct uart_softc *sc;
	phandle_t node;
	pcell_t clock, shift, iowidth;
	int err;

	if (!ofw_bus_status_okay(dev))
		return (ENXIO);
	if (!ofw_bus_is_compatible(dev, "brcm,bcm2835-aux-uart"))
		return (ENXIO);

	sc = device_get_softc(dev);
	sc->sc_class = &uart_mu_class;
	node = ofw_bus_get_node(dev);
	if ((err = uart_fdt_get_clock(node, &clock)) != 0)
		return (err);
	if (uart_fdt_get_shift(node, &shift) != 0)
		shift = uart_getregshift(sc->sc_class);
	if (uart_fdt_get_io_width(node, &iowidth) != 0)
		iowidth = uart_getregiowidth(sc->sc_class);

	err = uart_bus_probe(dev, (int)shift, (int)iowidth, (int)clock, 0, 0,
	    0);
	if (err != 0)
		return (err);
	device_set_desc(dev, "BCM2835 Mini-UART, uart_dev_mu.diff");
	return (BUS_PROBE_NOWILDCARD);
}

static int
rpibtmuAttach(device_t dev)
{
	int err;

	if ((err = device_set_unit(dev, RPIBTMU_UNIT)) != 0) {
		device_printf(dev, "unit %d taken (%d)\n", RPIBTMU_UNIT, err);
		return (err);
	}
	return (uart_bus_attach(dev));
}

static device_method_t rpibtmuMethods[] = {
	DEVMETHOD(device_probe,		rpibtmuProbe),
	DEVMETHOD(device_attach,	rpibtmuAttach),
	DEVMETHOD(device_detach,	uart_bus_detach),
	DEVMETHOD_END
};

static driver_t rpibtmuDriver = {
	"rpibtmu",
	rpibtmuMethods,
	sizeof(struct uart_softc),
};

DRIVER_MODULE(rpibtmu, simplebus, rpibtmuDriver, 0, 0);
MODULE_VERSION(rpibtmu, 1);
