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
 * hw.rpi5bt.pull=1 (0 by default, needs mode 2) also sets the pull of the
 * radio's inputs, pins 25 and 27, to up, the two 2-bit fields of word
 * 0x24 and no other bit, and puts them back at unload (the firmware leaves
 * them pulled down).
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

/*
 * A field of the window this part writes: the word at off, the rule that
 * sets it, the rule that puts it back, and the bits as found.
 */
struct rpi5btPinsField {
	unsigned	off;
	uint32_t	(*set)(uint32_t);
	uint32_t	(*restore)(uint32_t, uint32_t);
	bool		written;	/* the bits are ours */
	uint32_t	saved;		/* the word before the write */
};

static struct rpi5btPinsField rpi5btPinsMux = {
	RPI5BT_PINMUX_OFF, rpi5btPinMuxUart, rpi5btPinMuxRestore
};
static struct rpi5btPinsField rpi5btPinsPull = {
	RPI5BT_PULL_OFF, rpi5btPullUp, rpi5btPullRestore
};

static int	rpi5btPinsMode = RPI5BT_MODE_OFF;
static int	rpi5btPinsPullOpt = RPI5BT_PULLOPT_OFF;
static bool	rpi5btPinsDone;
static char	rpi5btPinsState[RPI5BT_TEXT_LEN] = "off";
static char	rpi5btPinsPullState[RPI5BT_TEXT_LEN] = "off";
static device_t	rpi5btPinsNexus;

SYSCTL_INT(_hw_rpi5bt, OID_AUTO, pins, CTLFLAG_RDTUN, &rpi5btPinsMode, 0,
    "Pin controller at load: 0 off, 1 read and log, 2 also set UART0 on "
    "pins 24-27");
SYSCTL_STRING(_hw_rpi5bt, OID_AUTO, pins_state, CTLFLAG_RD, rpi5btPinsState,
    0, "What hw.rpi5bt.pins did at this load");
SYSCTL_INT(_hw_rpi5bt, OID_AUTO, pull, CTLFLAG_RDTUN, &rpi5btPinsPullOpt, 0,
    "Pull of pins 25 and 27 at load, with hw.rpi5bt.pins=2: 0 as the "
    "firmware left it, 1 pull-up");
SYSCTL_STRING(_hw_rpi5bt, OID_AUTO, pull_state, CTLFLAG_RD,
    rpi5btPinsPullState, 0, "What hw.rpi5bt.pull did at this load");

static void
rpi5btPinsPullSetState(enum rpi5btPullState state, uint32_t old)
{

	rpi5btPullText(rpi5btPinsPullState, sizeof(rpi5btPinsPullState),
	    state, old);
}

/*
 * One word of the window, the field's: read it into *old, write the set
 * rule's word (or, with restore, the saved bits) and read it back.
 * Returns the word read back, or 0xffffffff if the window is taken.
 */
static uint32_t
rpi5btPinsWrite(device_t child, struct rpi5btPinsField *f, bool restore,
    uint32_t *old)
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
	*old = bus_read_4(res, f->off);
	bus_write_4(res, f->off, restore ? f->restore(*old, f->saved) :
	    f->set(*old));
	now = bus_read_4(res, f->off);
	(void)bus_release_resource(child, SYS_RES_MEMORY, rid, res);
	return (now);
}

/* Mode 2: UART0 on pins 24 to 27; one store, read back, logged. */
static void
rpi5btPinsSetUart(device_t child)
{
	uint32_t old, now;

	now = rpi5btPinsWrite(child, &rpi5btPinsMux, false, &old);
	if (now == 0xffffffffu) {
		snprintf(rpi5btPinsState, sizeof(rpi5btPinsState),
		    "not set: the register range is not free");
		return;
	}
	rpi5btPinsMux.saved = old;
	rpi5btPinsMux.written = true;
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

/* hw.rpi5bt.pull=1: pull-up on pins 25 and 27; one store, read back, logged. */
static void
rpi5btPinsSetPull(device_t child)
{
	uint32_t old, now;

	now = rpi5btPinsWrite(child, &rpi5btPinsPull, false, &old);
	if (now == 0xffffffffu) {
		rpi5btPinsPullSetState(RPI5BT_PULLSTATE_BUSY, 0);
		return;
	}
	rpi5btPinsPull.saved = old;
	rpi5btPinsPull.written = true;
	printf("rpi5bt: pins: word 0x%02x 0x%08x -> 0x%08x, read back "
	    "0x%08x\n", RPI5BT_PULL_OFF, old, rpi5btPullUp(old), now);
	rpi5btPinsPullSetState(now == rpi5btPullUp(old) ?
	    RPI5BT_PULLSTATE_SET : RPI5BT_PULLSTATE_DIFFERS, old);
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
	enum rpi5btPullOpt pull;
	device_t child;

	if (rpi5btPinsDone || device_get_unit(parent) != 0)
		return;
	mode = rpi5btModeGet("pins", &rpi5btPinsMode);
	TUNABLE_INT_FETCH("hw.rpi5bt.pull", &rpi5btPinsPullOpt);
	pull = rpi5btPullParse(rpi5btPinsPullOpt);
	if (pull == RPI5BT_PULLOPT_BAD) {
		printf("rpi5bt: hw.rpi5bt.pull=%d is not 0 or 1: off\n",
		    rpi5btPinsPullOpt);
		rpi5btPinsPullSetState(RPI5BT_PULLSTATE_BAD, 0);
		pull = RPI5BT_PULLOPT_OFF;
	} else if (pull == RPI5BT_PULLOPT_ON && mode != RPI5BT_MODE_USE) {
		rpi5btPinsPullSetState(RPI5BT_PULLSTATE_NEEDS_PINS, 0);
		pull = RPI5BT_PULLOPT_OFF;
	}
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
	if (pull == RPI5BT_PULLOPT_ON)
		rpi5btPinsSetPull(child);
	rpi5btDeleteChild(child);
}

/* Unload: put the fields back to what they were (the pull first). */
static void
rpi5btPinsRestore(void)
{
	device_t child;
	uint32_t old, now;

	if (!rpi5btPinsMux.written && !rpi5btPinsPull.written)
		return;
	child = rpi5btAddChild(rpi5btPinsNexus, "rpi5btpins");
	if (child == NULL)
		return;
	if (rpi5btPinsPull.written) {
		rpi5btPinsPull.written = false;
		now = rpi5btPinsWrite(child, &rpi5btPinsPull, true, &old);
		printf("rpi5bt: pins: word 0x%02x 0x%08x -> restored, read "
		    "back 0x%08x\n", RPI5BT_PULL_OFF, old, now);
		rpi5btPinsPullSetState(RPI5BT_PULLSTATE_RESTORED, 0);
	}
	if (rpi5btPinsMux.written) {
		rpi5btPinsMux.written = false;
		now = rpi5btPinsWrite(child, &rpi5btPinsMux, true, &old);
		printf("rpi5bt: pins: word 0x%02x 0x%08x -> restored, read "
		    "back 0x%08x\n", RPI5BT_PINMUX_OFF, old, now);
		snprintf(rpi5btPinsState, sizeof(rpi5btPinsState), "restored");
	}
	rpi5btDeleteChild(child);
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
