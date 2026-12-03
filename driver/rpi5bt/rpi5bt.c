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
 * rpi5bt: the Raspberry Pi 5's Bluetooth UART ("uarta") as a uart(4)
 * tty and its BT_ON line (GIO pin 29) through gpio(4), on GENERIC
 * booted by the UEFI firmware with ACPI, whose tables describe neither
 * (docs/pi5.md).  Compiled, not run.
 *
 * Two parts, each behind a loader tunable that is 0 (off) by default:
 *
 *   hw.rpi5bt.uart  1 check: one read of MCR, LCR and IER, logged;
 *                   2 attach uart(4) to the block (/dev/cuauN).
 *   hw.rpi5bt.gio   1 check: one read of the data and direction words
 *                   of GIO bank 0 and of the pin controller, logged;
 *                   2 hold bank 0 and offer BT_ON as pin 29 of a
 *                   gpio(4) controller, the only pin that can be set.
 *
 * Check mode adds a child of nexus0, reads, and removes the child
 * again before the load returns: nothing stays reserved, nothing is
 * written.  This file holds what both parts share.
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

int	rpi5btUartMode = RPI5BT_MODE_OFF;
int	rpi5btGioMode = RPI5BT_MODE_OFF;
char	rpi5btUartState[RPI5BT_TEXT_LEN] = "off";
char	rpi5btGioState[RPI5BT_TEXT_LEN] = "off";

SYSCTL_NODE(_hw, OID_AUTO, rpi5bt, CTLFLAG_RD | CTLFLAG_MPSAFE, 0,
    "Raspberry Pi 5 Bluetooth UART and BT_ON (compiled, not run)");
SYSCTL_INT(_hw_rpi5bt, OID_AUTO, uart, CTLFLAG_RDTUN, &rpi5btUartMode, 0,
    "Bluetooth UART at load: 0 off, 1 check only, 2 attach uart(4)");
SYSCTL_INT(_hw_rpi5bt, OID_AUTO, gio, CTLFLAG_RDTUN, &rpi5btGioMode, 0,
    "BT_ON on GIO 29 at load: 0 off, 1 check only, 2 gpio(4) provider");
SYSCTL_STRING(_hw_rpi5bt, OID_AUTO, uart_state, CTLFLAG_RD,
    rpi5btUartState, 0, "What hw.rpi5bt.uart did at this load");
SYSCTL_STRING(_hw_rpi5bt, OID_AUTO, gio_state, CTLFLAG_RD,
    rpi5btGioState, 0, "What hw.rpi5bt.gio did at this load");

enum rpi5btMode
rpi5btModeGet(const char *part, int *mode)
{
	char name[32];
	enum rpi5btMode m;

	snprintf(name, sizeof(name), "hw.rpi5bt.%s", part);
	TUNABLE_INT_FETCH(name, mode);
	m = rpi5btModeParse(*mode);
	if (m == RPI5BT_MODE_BAD) {
		printf("rpi5bt: %s=%d is not 0, 1 or 2: off\n", name, *mode);
		m = RPI5BT_MODE_OFF;
	}
	return (m);
}

/* Some device of devclass name is attached. */
static bool
rpi5btClassAttached(const char *name)
{
	devclass_t dc;
	device_t dev;
	bool found = false;
	int unit;

	bus_topo_lock();
	dc = devclass_find(name);
	for (unit = 0; dc != NULL && !found &&
	    unit < devclass_get_maxunit(dc); unit++) {
		dev = devclass_get_device(dc, unit);
		found = dev != NULL && device_is_attached(dev);
	}
	bus_topo_unlock();
	return (found);
}

enum rpi5btGuard
rpi5btGuardsHold(const char *part, bool forGio)
{
	struct rpi5btFacts f;
	enum rpi5btGuard guard;
	char *product, *vendor, *version, *sku;

	product = kern_getenv("smbios.system.product");
	vendor = kern_getenv("smbios.bios.vendor");
	version = kern_getenv("smbios.bios.version");
	sku = kern_getenv("smbios.system.sku");
	memset(&f, 0, sizeof(f));
	f.product = product;
	f.biosVendor = vendor;
	f.biosVersion = version;
	f.sku = sku;
	f.acpiAttached = rpi5btClassAttached("acpi");
	f.forGio = forGio;
	f.gpioAttached = forGio && rpi5btClassAttached("gpio");
	guard = rpi5btGuardCheck(&f);
	if (guard != RPI5BT_GUARD_OK)
		printf("rpi5bt: %s: not used: %s (product \"%s\", firmware "
		    "\"%s\" \"%s\", SKU \"%s\")\n", part,
		    rpi5btGuardText(guard), product != NULL ? product : "",
		    vendor != NULL ? vendor : "",
		    version != NULL ? version : "", sku != NULL ? sku : "");
	freeenv(sku);
	freeenv(version);
	freeenv(vendor);
	freeenv(product);
	return (guard);
}

device_t
rpi5btAddChild(device_t nexus, const char *name)
{
	device_t child;

	bus_topo_lock();
	child = BUS_ADD_CHILD(nexus, 0, name, DEVICE_UNIT_ANY);
	if (child != NULL)
		device_quiet(child);
	bus_topo_unlock();
	return (child);
}

void
rpi5btDeleteChild(device_t child)
{

	if (child == NULL)
		return;
	bus_topo_lock();
	(void)device_delete_child(device_get_parent(child), child);
	bus_topo_unlock();
}

int
rpi5btReadWords(device_t child, uint64_t base, uint32_t size,
    const uint32_t *offs, uint32_t *out, int n)
{
	struct resource *res;
	int i, rid = 0;

	res = bus_alloc_resource(child, SYS_RES_MEMORY, &rid, base,
	    base + size - 1, size, RF_ACTIVE);
	if (res == NULL)
		return (EBUSY);
	for (i = 0; i < n; i++)
		out[i] = bus_read_4(res, offs[i]);
	(void)bus_release_resource(child, SYS_RES_MEMORY, rid, res);
	return (0);
}

MODULE_VERSION(rpi5bt, 1);
MODULE_DEPEND(rpi5bt, acpi, 1, 1, 1);
MODULE_DEPEND(rpi5bt, gpiobus, 1, 1, 1);
