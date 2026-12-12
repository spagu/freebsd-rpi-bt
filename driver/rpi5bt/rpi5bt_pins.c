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
 * rpi5bt, pin controller: one read of the 0x30 bytes of pinctrl@7d504100
 * (docs/pi5.md), logged as 12 words in three lines, and with mode 2 the
 * function of the radio's UART pins 24 to 27.  Behind hw.rpi5bt.pins,
 * 0 by default: 1 reads and logs, nothing written; 2 also sets the UART0
 * function on pins 24 to 27 (BT_RTS, BT_CTS, BT_TXD, BT_RXD), the 16 bits
 * of word 0x0c that belong to them and no other bit, and puts the old
 * bits back when the module unloads.  The firmware leaves these pins as
 * plain GPIO, so without mode 2 nothing reaches the radio's UART pins.
 *
 * Like check mode of the UART part, it adds a child of nexus0, reserves
 * the window, reads (writes), releases and deletes the child before the
 * load returns; unload does the same once more to restore.  The child is
 * named rpi5btpins and no driver takes it.
 */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/bus.h>
#include <sys/kernel.h>
#include <sys/module.h>
#include <sys/rman.h>
#include <sys/sysctl.h>

#include <machine/bus.h>
#include <machine/resource.h>

#include "rpi5btrule.h"
#include "rpi5bt_var.h"

SYSCTL_DECL(_hw_rpi5bt);

static int	rpi5btPinsMode = RPI5BT_MODE_OFF;
static bool	rpi5btPinsDone;
static bool	rpi5btPinsWritten;	/* the function bits are ours */
static uint32_t	rpi5btPinsSaved;	/* word 0x0c before the write */
static char	rpi5btPinsState[RPI5BT_TEXT_LEN] = "off";
static device_t	rpi5btPinsNexus;

SYSCTL_INT(_hw_rpi5bt, OID_AUTO, pins, CTLFLAG_RDTUN, &rpi5btPinsMode, 0,
    "Pin controller at load: 0 off, 1 read and log, 2 also set UART0 on "
    "pins 24-27");
SYSCTL_STRING(_hw_rpi5bt, OID_AUTO, pins_state, CTLFLAG_RD, rpi5btPinsState,
    0, "What hw.rpi5bt.pins did at this load");

/*
 * Word 0x0c, the radio's pins: read it into *old, write the UART0 function
 * (or, with restore, the saved bits) and read it back.  Returns the word
 * read back, or 0xffffffff if the window is taken.
 */
static uint32_t
rpi5btPinsWrite(device_t child, bool restore, uint32_t *old)
{
	struct resource *res;
	uint32_t now;
	int rid = 0;

	res = bus_alloc_resource(child, SYS_RES_MEMORY, &rid,
	    rpi5btAcpiAddr(RPI5BT_PINCTRL_DTB),
	    rpi5btAcpiAddr(RPI5BT_PINCTRL_DTB) + RPI5BT_PINCTRL_SIZE - 1,
	    RPI5BT_PINCTRL_SIZE, RF_ACTIVE);
	if (res == NULL)
		return (0xffffffffu);
	*old = bus_read_4(res, RPI5BT_PINMUX_OFF);
	bus_write_4(res, RPI5BT_PINMUX_OFF, restore ?
	    rpi5btPinMuxRestore(*old, rpi5btPinsSaved) :
	    rpi5btPinMuxUart(*old));
	now = bus_read_4(res, RPI5BT_PINMUX_OFF);
	(void)bus_release_resource(child, SYS_RES_MEMORY, rid, res);
	return (now);
}

/* Mode 2: UART0 on pins 24 to 27; one store, read back, logged. */
static void
rpi5btPinsSetUart(device_t child)
{
	uint32_t old, now;

	now = rpi5btPinsWrite(child, false, &old);
	if (now == 0xffffffffu) {
		snprintf(rpi5btPinsState, sizeof(rpi5btPinsState),
		    "not set: the register range is not free");
		return;
	}
	rpi5btPinsSaved = old;
	rpi5btPinsWritten = true;
	printf("rpi5bt: pins: word 0x%02x 0x%08x -> 0x%08x, read back "
	    "0x%08x\n", RPI5BT_PINMUX_OFF, old, rpi5btPinMuxUart(old), now);
	if (now == rpi5btPinMuxUart(old))
		snprintf(rpi5btPinsState, sizeof(rpi5btPinsState),
		    "uart function set (was 0x%04x)",
		    old & RPI5BT_PINMUX_MASK);
	else
		snprintf(rpi5btPinsState, sizeof(rpi5btPinsState),
		    "uart function written, read back differs (was 0x%04x)",
		    old & RPI5BT_PINMUX_MASK);
}

static void
rpi5btPinsDump(device_t child)
{
	uint32_t offs[RPI5BT_PINCTRL_WORDS], w[RPI5BT_PINCTRL_WORDS];
	char row[RPI5BT_TEXT_LEN];
	unsigned i;

	for (i = 0; i < RPI5BT_PINCTRL_WORDS; i++)
		offs[i] = i * 4;
	if (rpi5btReadWords(child, rpi5btAcpiAddr(RPI5BT_PINCTRL_DTB),
	    RPI5BT_PINCTRL_SIZE, offs, w, RPI5BT_PINCTRL_WORDS) != 0) {
		printf("rpi5bt: pins: %s\n",
		    rpi5btGuardText(RPI5BT_GUARD_RESERVE));
		return;
	}
	for (i = 0; i < RPI5BT_PINCTRL_WORDS; i += RPI5BT_PINS_ROW_WORDS)
		if (rpi5btPinsRow(row, sizeof(row), i, w + i,
		    RPI5BT_PINS_ROW_WORDS) != 0)
			printf("rpi5bt: %s\n", row);
}

static void
rpi5btPinsIdentify(driver_t *driver, device_t parent)
{
	enum rpi5btMode mode;
	device_t child;

	if (rpi5btPinsDone || device_get_unit(parent) != 0)
		return;
	mode = rpi5btModeGet("pins", &rpi5btPinsMode);
	if (mode == RPI5BT_MODE_OFF)
		return;
	if (rpi5btGuardsHold("pins") != RPI5BT_GUARD_OK)
		return;
	snprintf(rpi5btPinsState, sizeof(rpi5btPinsState), "read");
	rpi5btPinsDone = true;
	rpi5btPinsNexus = parent;
	child = rpi5btAddChild(parent, "rpi5btpins");
	if (child == NULL) {
		printf("rpi5bt: pins: %s\n",
		    rpi5btGuardText(RPI5BT_GUARD_CHILD));
		return;
	}
	rpi5btPinsDump(child);
	if (mode == RPI5BT_MODE_USE)
		rpi5btPinsSetUart(child);
	rpi5btDeleteChild(child);
}

/* Unload: put the 16 bits of pins 24 to 27 back to what they were. */
static void
rpi5btPinsRestore(void)
{
	device_t child;
	uint32_t old, now;

	if (!rpi5btPinsWritten)
		return;
	rpi5btPinsWritten = false;
	child = rpi5btAddChild(rpi5btPinsNexus, "rpi5btpins");
	if (child == NULL)
		return;
	now = rpi5btPinsWrite(child, true, &old);
	rpi5btDeleteChild(child);
	printf("rpi5bt: pins: word 0x%02x 0x%08x -> restored, read back "
	    "0x%08x\n", RPI5BT_PINMUX_OFF, old, now);
	snprintf(rpi5btPinsState, sizeof(rpi5btPinsState), "restored");
}

static int
rpi5btPinsEvent(module_t mod, int what, void *arg)
{

	if (what == MOD_UNLOAD)
		rpi5btPinsRestore();
	return (0);
}

static int
rpi5btPinsProbe(device_t dev)
{

	return (ENXIO);
}

static device_method_t rpi5btPinsMethods[] = {
	DEVMETHOD(device_identify,	rpi5btPinsIdentify),
	DEVMETHOD(device_probe,		rpi5btPinsProbe),
	DEVMETHOD_END
};

static driver_t rpi5btPinsDriver = {
	"rpi5btpins",
	rpi5btPinsMethods,
	0,
};

DRIVER_MODULE(rpi5bt_pins, nexus, rpi5btPinsDriver, rpi5btPinsEvent, NULL);
