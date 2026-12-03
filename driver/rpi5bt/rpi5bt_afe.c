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
 * rpi5bt, UART part: hardware flow control behind hw.rpi5bt.afe (0 by
 * default).  With 1 the UART probes with rpi5btAfeClass instead of
 * uart_ns8250_class: the ns8250 methods, exported by
 * dev/uart/uart_dev_ns8250.h:48-61, in the table of uart_dev_ns8250.c:
 * 462-477, as uart_dev_snps.c:89-104 builds its class, except attach and
 * detach.
 *
 * Attach runs ns8250_bus_attach(), which caches MCR (uart_dev_ns8250.c:
 * 591), then sets the auto flow control bit (bit 5; that the bcm7271
 * block has it there is not documented [U]) in the register and the
 * cache under the hardware lock and reads it back; if the read-back
 * differs, the old value goes back and the state says so.  setsig
 * rewrites MCR from the cache and changes only DTR and RTS (:1088-1093);
 * param and the other methods do not write MCR after probe.  With AFE
 * the RTS bit gates automatic RTS: the first open raises it (tty.c:328-
 * 329), the last close drops it (uart_tty.c:190-191).
 *
 * sc_hwiflow and sc_hwoflow stay 0, so the tty layer never sends the
 * IFLOW and OFLOW ioctls (uart_tty.c:186-189,298-302), whose ns8250 form
 * writes a 16650 EFR through LCR 0xbf (uart_dev_ns8250.c:742-770); no
 * termios CRTSCTS is needed, and the tools clear it.
 *
 * Detach clears the bit before ns8250_bus_detach().  uart_bus_probe()
 * compiles the class's method cache (kobj_init, uart_core.c:517) and
 * uart(4) never releases it; rpi5btAfeUnload() frees it once the child
 * is gone.
 */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/bus.h>
#include <sys/kernel.h>
#include <sys/kobj.h>
#include <sys/lock.h>
#include <sys/mutex.h>
#include <sys/sysctl.h>

#include <machine/bus.h>

#include <dev/ic/ns16550.h>
#include <dev/uart/uart.h>
#include <dev/uart/uart_bus.h>
#include <dev/uart/uart_dev_ns8250.h>

#include "uart_if.h"

#include "rpi5btrule.h"
#include "rpi5bt_var.h"

SYSCTL_DECL(_hw_rpi5bt);

static int	rpi5btAfeMode = RPI5BT_AFE_OFF;
static char	rpi5btAfeState[RPI5BT_TEXT_LEN] = "off";

SYSCTL_INT(_hw_rpi5bt, OID_AUTO, afe, CTLFLAG_RDTUN, &rpi5btAfeMode, 0,
    "Bluetooth UART auto flow control (MCR bit 5): 0 off, 1 on");
SYSCTL_STRING(_hw_rpi5bt, OID_AUTO, afe_state, CTLFLAG_RD,
    rpi5btAfeState, 0, "What hw.rpi5bt.afe did at this load");

static int	rpi5btAfeAttach(struct uart_softc *sc);
static int	rpi5btAfeDetach(struct uart_softc *sc);

static kobj_method_t rpi5btAfeMethods[] = {
	KOBJMETHOD(uart_attach,		rpi5btAfeAttach),
	KOBJMETHOD(uart_detach,		rpi5btAfeDetach),
	KOBJMETHOD(uart_flush,		ns8250_bus_flush),
	KOBJMETHOD(uart_getsig,		ns8250_bus_getsig),
	KOBJMETHOD(uart_ioctl,		ns8250_bus_ioctl),
	KOBJMETHOD(uart_ipend,		ns8250_bus_ipend),
	KOBJMETHOD(uart_param,		ns8250_bus_param),
	KOBJMETHOD(uart_probe,		ns8250_bus_probe),
	KOBJMETHOD(uart_receive,	ns8250_bus_receive),
	KOBJMETHOD(uart_setsig,		ns8250_bus_setsig),
	KOBJMETHOD(uart_transmit,	ns8250_bus_transmit),
	KOBJMETHOD(uart_txbusy,		ns8250_bus_txbusy),
	KOBJMETHOD(uart_grab,		ns8250_bus_grab),
	KOBJMETHOD(uart_ungrab,		ns8250_bus_ungrab),
	KOBJMETHOD_END
};

static struct uart_class rpi5btAfeClass = {
	"rpi5bt-afe",
	rpi5btAfeMethods,
	sizeof(struct ns8250_softc),
	.uc_ops = &uart_ns8250_ops,
	.uc_range = 8,
	.uc_rclk = RPI5BT_UART_RCLK,
	.uc_rshift = RPI5BT_UART_REGSHIFT
};

static void
rpi5btAfeSetState(enum rpi5btAfe afe, uint32_t wrote, uint32_t readBack)
{

	rpi5btAfeText(rpi5btAfeState, sizeof(rpi5btAfeState), afe, wrote,
	    readBack);
}

/* ns8250's attach, then AFE in the register and in its MCR cache. */
static int
rpi5btAfeAttach(struct uart_softc *sc)
{
	struct ns8250_softc *ns8250 = (struct ns8250_softc *)sc;
	struct uart_bas *bas = &sc->sc_bas;
	enum rpi5btAfe afe;
	uint32_t readBack, want;
	int error;

	error = ns8250_bus_attach(sc);
	if (error != 0)
		return (error);
	mtx_lock_spin(sc->sc_hwmtx);
	want = rpi5btMcrAfe(ns8250->mcr, true);
	uart_setreg(bas, REG_MCR, want);
	uart_barrier(bas);
	readBack = (uint32_t)uart_getreg(bas, REG_MCR);
	if (rpi5btMcrAfeOk(want, readBack)) {
		ns8250->mcr = (uint8_t)want;
		afe = RPI5BT_AFE_ON;
	} else {
		uart_setreg(bas, REG_MCR, ns8250->mcr);
		uart_barrier(bas);
		afe = RPI5BT_AFE_NOT_TAKEN;
	}
	mtx_unlock_spin(sc->sc_hwmtx);
	rpi5btAfeSetState(afe, want, readBack);
	if (afe != RPI5BT_AFE_ON)
		device_printf(sc->sc_dev, "afe %s\n", rpi5btAfeState);
	return (0);
}

/* AFE off in the register and the cache, then ns8250's detach. */
static int
rpi5btAfeDetach(struct uart_softc *sc)
{
	struct ns8250_softc *ns8250 = (struct ns8250_softc *)sc;

	mtx_lock_spin(sc->sc_hwmtx);
	ns8250->mcr = (uint8_t)rpi5btMcrAfe(ns8250->mcr, false);
	uart_setreg(&sc->sc_bas, REG_MCR, ns8250->mcr);
	uart_barrier(&sc->sc_bas);
	mtx_unlock_spin(sc->sc_hwmtx);
	return (ns8250_bus_detach(sc));
}

struct uart_class *
rpi5btAfeClassGet(void)
{
	enum rpi5btAfe afe;

	TUNABLE_INT_FETCH("hw.rpi5bt.afe", &rpi5btAfeMode);
	afe = rpi5btAfeParse(rpi5btAfeMode);
	if (afe == RPI5BT_AFE_BAD) {
		printf("rpi5bt: hw.rpi5bt.afe=%d is not 0 or 1: off\n",
		    rpi5btAfeMode);
		rpi5btAfeSetState(afe, 0, 0);
	}
	return (afe == RPI5BT_AFE_ON ? &rpi5btAfeClass : &uart_ns8250_class);
}

void
rpi5btAfeUnload(void)
{

	/*
	 * Called once the child is deleted: no softc of the class is left,
	 * and uart(4) never drops the references kobj_init() counted.
	 */
	if (rpi5btAfeClass.ops == NULL)
		return;
	rpi5btAfeClass.refs = 0;
	kobj_class_free((kobj_class_t)&rpi5btAfeClass);
}
